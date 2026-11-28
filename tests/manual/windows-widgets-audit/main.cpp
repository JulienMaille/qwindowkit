#include <QWKWidgets/widgetwindowagent.h>
#include <QtCore/QAbstractNativeEventFilter>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

#include <windows.h>

#include <cstdio>
#include <cstring>

class NestedMessage : public QAbstractNativeEventFilter {
public:
    HWND target{};
    HWND other{};
    int calls{};

    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override {
        const auto *msg = static_cast<const MSG *>(message);
        if (msg && msg->hwnd == target && msg->message == WM_NCCALCSIZE) {
            ++calls;
            SendMessageW(other, WM_NULL, 0, 0);
        }
        return false;
    }
};

static LRESULT hit(QWidget &window, QPoint point) {
    const auto hwnd = reinterpret_cast<HWND>(window.winId());
    const double dpr = window.windowHandle()->devicePixelRatio();
    POINT screen{qRound(point.x() * dpr), qRound(point.y() * dpr)};
    if (!ClientToScreen(hwnd, &screen))
        qFatal("ClientToScreen failed");
    return SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(screen.x, screen.y));
}

static LRESULT captionHit(const char *constraint) {
    QWidget window;
    QWK::WidgetWindowAgent agent;
    QWidget title(&window);
    agent.setup(&window);
    agent.setTitleBar(&title);
    window.resize(400, 300);
    if (std::strcmp(constraint, "width") == 0)
        window.setFixedWidth(400);
    if (std::strcmp(constraint, "height") == 0)
        window.setFixedHeight(300);
    title.setGeometry(0, 0, 400, 48);
    window.show();
    QCoreApplication::processEvents();
    const auto body = hit(window, {200, 150});
    const auto caption = hit(window, {200, 28});
    std::printf("constraint=%s body=%lld caption=%lld min=%dx%d max=%dx%d\n", constraint,
                static_cast<long long>(body), static_cast<long long>(caption),
                window.minimumWidth(), window.minimumHeight(), window.maximumWidth(),
                window.maximumHeight());
    if (body != HTCLIENT)
        qFatal("Unexpected client hit");
    return caption;
}

static RECT calcSize(HWND handle, bool nested) {
    RECT frame{200, 200, 600, 500};
    SendMessageW(handle, WM_NCCALCSIZE, FALSE, reinterpret_cast<LPARAM>(&frame));
    std::printf("calcSize nested=%d left=%ld top=%ld right=%ld bottom=%ld\n", nested, frame.left,
                frame.top, frame.right, frame.bottom);
    return frame;
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const bool borders = argc == 2 && std::strcmp(argv[1], "ON") == 0;
    const auto unconstrained = captionHit("none");
    const auto width = captionHit("width");
    const auto height = captionHit("height");

    QWidget first;
    QWidget second;
    QWK::WidgetWindowAgent firstAgent;
    QWK::WidgetWindowAgent secondAgent;
    firstAgent.setup(&first);
    secondAgent.setup(&second);
    first.show();
    second.show();
    QCoreApplication::processEvents();
    NestedMessage filter;
    filter.target = reinterpret_cast<HWND>(first.winId());
    filter.other = reinterpret_cast<HWND>(second.winId());
    const RECT baseline = calcSize(filter.target, false);
    app.installNativeEventFilter(&filter);
    const RECT nested = calcSize(filter.target, true);
    app.removeNativeEventFilter(&filter);
    std::printf("nested-deliveries=%d top-delta=%ld\n", filter.calls, nested.top - baseline.top);
    if (unconstrained != HTCAPTION)
        return 1;
    const auto expected = borders ? HTCAPTION : HTCLIENT;
    if (width != expected || height != expected)
        return 2;
    return 0;
}
