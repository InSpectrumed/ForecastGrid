#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QRegularExpression>
#include <QTimer>
#include <QDateTime>
#include <QList>
#include <windows.h>
#include "WebView2.h"

template <typename Interface, typename Arg1, typename Arg2, typename Func>
class CallbackHandler : public Interface {
    ULONG refCount = 1;
    IID interfaceId;
    Func func;
public:
    CallbackHandler(REFIID iid, Func f) : interfaceId(iid), func(f) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == interfaceId) {
            *ppv = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refCount; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG res = --refCount;
        if (res == 0) delete this;
        return res;
    }
    HRESULT STDMETHODCALLTYPE Invoke(Arg1 arg1, Arg2 arg2) override {
        return func(arg1, arg2);
    }
};

template <typename Interface, typename Arg1, typename Arg2, typename Func>
CallbackHandler<Interface, Arg1, Arg2, Func>* MakeHandler(REFIID iid, Func f) {
    return new CallbackHandler<Interface, Arg1, Arg2, Func>(iid, f);
}

typedef HRESULT(STDAPICALLTYPE* CreateCoreWebView2EnvironmentWithOptionsFunc)(
    PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);

struct BrowserInstance {
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2* webview = nullptr;
    QQuickItem* pane = nullptr;
    QObject* urlInput = nullptr;
    QString lastCoords;
    QString lastTime;
    qint64 ignoreUntilMs = 0;
};
QString extractCoords(const QString& url) {
    static QRegularExpression rx(R"((-?\d+\.\d+,-?\d+\.\d+,\d+(?:\.\d+)?))");
    auto match = rx.match(url);
    return match.hasMatch() ? match.captured(1) : QString();
}

QString replaceCoords(const QString& targetUrl, const QString& newCoords) {
    static QRegularExpression rx(R"((-?\d+\.\d+,-?\d+\.\d+,\d+(?:\.\d+)?))");
    QString updated = targetUrl;
    if (updated.contains(rx)) updated.replace(rx, newCoords);
    return updated;
}

QString setForecastTimeInUrl(const QString& url, const QString& newTime) {
    if (newTime.isEmpty()) return url;

    static QRegularExpression timeRx(R"(,(\d{4}-\d{2}-\d{2}-\d{2}))");
    QString updated = url;
    if (updated.contains(timeRx)) {
        updated.replace(timeRx, "," + newTime);
        return updated;
    }

    static QRegularExpression coordsRx(R"(,(-?\d+\.\d+,-?\d+\.\d+,\d+(?:\.\d+)?))");
    if (updated.contains(coordsRx)) {
        updated.replace(coordsRx, "," + newTime + R"(,\1)");
    }
    return updated;
}

void applyTimeToBrowser(BrowserInstance* target, const QString& forecastTime, qint64 nowMs) {
    if (!target || !target->webview || !target->urlInput || forecastTime.isEmpty()) return;

    QString currentUrl = target->urlInput->property("text").toString();
    QString updatedUrl = setForecastTimeInUrl(currentUrl, forecastTime);

    if (updatedUrl != currentUrl) {
        target->ignoreUntilMs = nowMs + 600;
        target->lastTime = forecastTime;
        target->urlInput->setProperty("text", updatedUrl);

        QDateTime dt = QDateTime::fromString(forecastTime, "yyyy-MM-dd-HH");
        qint64 timestampMs = dt.isValid() ? dt.toMSecsSinceEpoch() : 0;

        QString js = QString(R"(
            (function() {
                const ts = %2;
                if (ts <= 0) return;

                window.history.replaceState(null, '', '%1');
                const st = window.__windyStore || (window.W && window.W.store);
                if (st && typeof st.set === 'function') {
                    st.set('timestamp', ts);
                    setTimeout(() => {
                        if (typeof st.get === 'function' && Math.abs(st.get('timestamp') - ts) > 3600000) {
                            const threeHours = 3 * 3600 * 1000;
                            const roundedTs = Math.round(ts / threeHours) * threeHours;
                            st.set('timestamp', roundedTs);
                        }
                    }, 50);
                } else if (window.W && window.W.broadcast && typeof window.W.broadcast.fire === 'function') {
                    window.W.broadcast.fire('rqstOpen', 'picker', { timestamp: ts });
                }
            })();
        )").arg(updatedUrl).arg(timestampMs);

        target->webview->ExecuteScript(reinterpret_cast<LPCWSTR>(js.utf16()), nullptr);
    }
}
void attachBrowser(ICoreWebView2Environment* env, QQuickWindow* window,
                   BrowserInstance* self, const QList<BrowserInstance*>& allBrowsers, QObject* rootCtrl) {
    Q_UNUSED(rootCtrl);
    if (!env || !window || !self->pane) return;

    HWND mainHwnd = reinterpret_cast<HWND>(window->winId());

    HWND clipHwnd = CreateWindowExW(
        0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        0, 0, 100, 100,
        mainHwnd, nullptr, GetModuleHandle(nullptr), nullptr
    );

    QString initialUrl = self->pane->property("targetUrl").toString();
    self->lastCoords = extractCoords(initialUrl);

    auto ctrlHandler = MakeHandler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(
        IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
        [clipHwnd, window, self, allBrowsers, initialUrl](HRESULT res, ICoreWebView2Controller* controller) -> HRESULT {
            if (FAILED(res) || !controller) return res;

            self->controller = controller;
            self->controller->AddRef();

            auto updateBounds = [window, clipHwnd, self]() {
                if (!self->controller || !clipHwnd) return;
                qreal dpr = window->effectiveDevicePixelRatio();
                QPointF topLeft = self->pane->mapToScene(QPointF(0, 0));

                int x = static_cast<int>(topLeft.x() * dpr);
                int y = static_cast<int>(topLeft.y() * dpr);
                int w = static_cast<int>(self->pane->width() * dpr);
                int h = static_cast<int>(self->pane->height() * dpr);

                SetWindowPos(clipHwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);

                // Обрізаємо сторінку з усіх 4 сторін
                int anchorL = static_cast<int>(0 * dpr);
                int anchorT = static_cast<int>(0 * dpr);
                int anchorR = static_cast<int>(0 * dpr);
                int anchorB = static_cast<int>(70 * dpr);
                RECT webBounds = { -anchorL, -anchorT, w + anchorR, h + anchorB };
                self->controller->put_Bounds(webBounds);
            };
            updateBounds();

            ICoreWebView2* webview = nullptr;
            controller->get_CoreWebView2(&webview);
            if (webview) {
                self->webview = webview;

                QString hookScript = R"(
                    (function() {
                        window.__isSyncing = false;
                        const attachLiveEvents = function(mapObj) {
                            if (!mapObj || mapObj.__liveHooked) return;
                            mapObj.__liveHooked = true;
                            if (typeof mapObj.on === 'function') {
                                mapObj.on('move', function() {
                                    if (window.__isSyncing) return;
                                    try {
                                        const c = mapObj.getCenter();
                                        let z = mapObj.getZoom();
                                        const isMapLibre = (typeof mapObj.jumpTo === 'function' && typeof mapObj.setView !== 'function');
                                        if (isMapLibre) z = z + 1;
                                        window.chrome.webview.postMessage('SYNC:' + c.lat.toFixed(4) + ',' + c.lng.toFixed(4) + ',' + z.toFixed(2));
                                    } catch (e) {}
                                });
                            }
                        };

                        const origCall = Function.prototype.call;
                        Function.prototype.call = function(thisArg, ...args) {
                            if (thisArg && typeof thisArg === 'object') {
                                if (!window.__windyMap &&
                                    ((typeof thisArg.setView === 'function' && typeof thisArg.panTo === 'function') ||
                                     (typeof thisArg.jumpTo === 'function' && typeof thisArg.flyTo === 'function'))) {
                                    window.__windyMap = thisArg;
                                    attachLiveEvents(thisArg);
                                }
                                if (!window.__windyStore &&
                                    typeof thisArg.get === 'function' &&
                                    typeof thisArg.set === 'function' &&
                                    typeof thisArg.on === 'function') {
                                    try {
                                        if (thisArg.get('timestamp') !== undefined) {
                                            window.__windyStore = thisArg;
                                        }
                                    } catch (e) {}
                                }
                            }
                            return origCall.apply(this, [thisArg, ...args]);
                        };
                    })();
                )";
                webview->AddScriptToExecuteOnDocumentCreated(reinterpret_cast<LPCWSTR>(hookScript.utf16()), nullptr);
                EventRegistrationToken msgToken;
                auto webMsgHandler = MakeHandler<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
                    IID_ICoreWebView2WebMessageReceivedEventHandler,
                    [self, allBrowsers](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                        LPWSTR msgRaw = nullptr;
                        args->TryGetWebMessageAsString(&msgRaw);
                        if (!msgRaw) return S_OK;

                        QString msg = QString::fromWCharArray(msgRaw);
                        CoTaskMemFree(msgRaw);

                        if (msg.startsWith("SYNC:")) {
                            QString newCoords = msg.mid(5);
                            if (newCoords == self->lastCoords) return S_OK;
                            self->lastCoords = newCoords;

                            QStringList parts = newCoords.split(',');
                            if (parts.size() == 3) {
                                qint64 now = QDateTime::currentMSecsSinceEpoch();
                                for (BrowserInstance* other : allBrowsers) {
                                    if (other == self || !other->webview) continue;

                                    other->ignoreUntilMs = now + 500;
                                    other->lastCoords = newCoords;

                                    if (other->urlInput) {
                                        QString otherUrl = other->urlInput->property("text").toString();
                                        QString updatedUrl = replaceCoords(otherUrl, newCoords);
                                        if (updatedUrl != otherUrl) {
                                            other->urlInput->setProperty("text", updatedUrl);
                                        }
                                    }

                                    QString js = QString(R"(
                                        (function() {
                                            window.__isSyncing = true;
                                            clearTimeout(window.__syncTimer);
                                            window.__syncTimer = setTimeout(() => { window.__isSyncing = false; }, 350);

                                            const m = window.__windyMap || (window.W && window.W.map);
                                            const z = parseFloat(%3);
                                            if (m) {
                                                if (typeof m.setView === 'function') {
                                                    m.setView([%1, %2], z, { animate: false });
                                                } else if (typeof m.jumpTo === 'function') {
                                                    m.jumpTo({ center: [%2, %1], zoom: z - 1 });
                                                }
                                            }
                                        })();
                                    )").arg(parts.at(0), parts.at(1), parts.at(2));

                                    other->webview->ExecuteScript(reinterpret_cast<LPCWSTR>(js.utf16()), nullptr);
                                }
                            }
                        }
                        return S_OK;
                    });
                webview->add_WebMessageReceived(webMsgHandler, &msgToken);

                EventRegistrationToken srcToken;
                auto sourceChangedHandler = MakeHandler<ICoreWebView2SourceChangedEventHandler, ICoreWebView2*, ICoreWebView2SourceChangedEventArgs*>(
                    IID_ICoreWebView2SourceChangedEventHandler,
                    [self](ICoreWebView2* sender, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
                        LPWSTR uriRaw = nullptr;
                        sender->get_Source(&uriRaw);
                        if (!uriRaw) return S_OK;

                        QString currentUrl = QString::fromWCharArray(uriRaw);
                        CoTaskMemFree(uriRaw);

                        if (self->urlInput) self->urlInput->setProperty("text", currentUrl);
                        return S_OK;
                    });
                webview->add_SourceChanged(sourceChangedHandler, &srcToken);

                QTimer* reloadWatcher = new QTimer(window);
                QObject::connect(reloadWatcher, &QTimer::timeout, [self, lastReload = 0]() mutable {
                    int currentReload = self->pane->property("reloadCount").toInt();
                    if (currentReload != lastReload) {
                        lastReload = currentReload;
                        QString reqUrl = self->pane->property("targetUrl").toString();
                        if (self->webview && !reqUrl.isEmpty()) {
                            self->webview->Navigate(reinterpret_cast<LPCWSTR>(reqUrl.utf16()));
                        }
                    }
                });
                reloadWatcher->start(150);

                webview->Navigate(reinterpret_cast<LPCWSTR>(initialUrl.utf16()));
            }

            QObject::connect(self->pane, &QQuickItem::xChanged, updateBounds);
            QObject::connect(self->pane, &QQuickItem::yChanged, updateBounds);
            QObject::connect(self->pane, &QQuickItem::widthChanged, updateBounds);
            QObject::connect(self->pane, &QQuickItem::heightChanged, updateBounds);

            QObject::connect(window, &QObject::destroyed, [self, clipHwnd]() {
                if (self->webview) { self->webview->Release(); self->webview = nullptr; }
                if (self->controller) { self->controller->Close(); self->controller->Release(); self->controller = nullptr; }
                if (clipHwnd) { DestroyWindow(clipHwnd); }
            });
            return S_OK;
        });

    env->CreateCoreWebView2Controller(clipHwnd, ctrlHandler);
}
int main(int argc, char *argv[]) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QGuiApplication app(argc, argv);

    QQmlApplicationEngine engine;
    engine.load(QUrl(QStringLiteral("qrc:/main.qml")));
    if (engine.rootObjects().isEmpty()) return -1;

    QQuickWindow* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    QObject* rootCtrl = window->findChild<QObject*>("rootController");

    static BrowserInstance browsers[4];
    QList<BrowserInstance*> browserList;

    for (int i = 0; i < 4; ++i) {
        QString num = QString::number(i + 1);
        browsers[i].pane = window->findChild<QQuickItem*>("pane" + num);
        browsers[i].urlInput = window->findChild<QObject*>("input" + num);
        browserList.append(&browsers[i]);
    }

    if (rootCtrl) {
        QTimer* globalTimeWatcher = new QTimer(window);
        QObject::connect(globalTimeWatcher, &QTimer::timeout, [browserList, rootCtrl, lastTrigger = 0]() mutable {
            int currentTrigger = rootCtrl->property("timeChangeTrigger").toInt();
            if (currentTrigger != lastTrigger) {
                lastTrigger = currentTrigger;
                QString forecastTime = rootCtrl->property("selectedForecastTime").toString();
                qint64 now = QDateTime::currentMSecsSinceEpoch();

                for (BrowserInstance* b : browserList) {
                    applyTimeToBrowser(b, forecastTime, now);
                }
            }
        });
        globalTimeWatcher->start(120);
    }

    HMODULE loader = LoadLibraryW(L"WebView2Loader.dll");
    if (!loader) return -1;

    auto createEnv = reinterpret_cast<CreateCoreWebView2EnvironmentWithOptionsFunc>(
        GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions"));

    if (createEnv) {
        auto envHandler = MakeHandler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>(
            IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
            [window, browserList, rootCtrl](HRESULT res, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(res) || !env) return res;
                for (BrowserInstance* b : browserList) {
                    attachBrowser(env, window, b, browserList, rootCtrl);
                }
                return S_OK;
            });
        createEnv(nullptr, nullptr, nullptr, envHandler);
    }

    return app.exec();
}
