#include <QWKWidgets/widgetwindowagent.h>
#include <QtCore/QElapsedTimer>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QWidget>

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <vector>

static LRESULT hit(QWidget &window, QPoint point) {
    const auto hwnd = reinterpret_cast<HWND>(window.winId());
    const double dpr = window.windowHandle()->devicePixelRatio();
    POINT screen{qRound(point.x() * dpr), qRound(point.y() * dpr)};
    if (!ClientToScreen(hwnd, &screen))
        qFatal("ClientToScreen failed");
    return SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(screen.x, screen.y));
}

static void reparentControl(bool systemButton) {
    QWidget from;
    QWidget to;
    QWidget title(&from);
    QPushButton control(&title);
    QWK::WidgetWindowAgent agent;
    agent.setup(&from);
    agent.setTitleBar(&title);
    from.setGeometry(100, 150, 400, 300);
    to.setGeometry(550, 150, 400, 300);
    title.setGeometry(0, 0, 400, 48);
    const QRect geometry(100, 10, 60, 32);
    control.setGeometry(geometry);
    from.show();
    to.show();
    QCoreApplication::processEvents();
    const auto before = hit(from, {120, 25});
    if (systemButton)
        agent.setSystemButton(QWK::WindowAgentBase::Maximize, &control);
    else
        agent.setHitTestVisible(&control, true);
    const auto registered = hit(from, {120, 25});
    control.setParent(&to);
    control.setGeometry(geometry);
    control.show();
    QCoreApplication::processEvents();
    const auto moved = hit(from, {120, 25});
    control.setParent(&title);
    control.setGeometry(geometry);
    control.show();
    QCoreApplication::processEvents();
    const auto returned = hit(from, {120, 25});
    if (systemButton)
        agent.setSystemButton(QWK::WindowAgentBase::Maximize, nullptr);
    else
        agent.setHitTestVisible(&control, false);
    const auto removed = hit(from, {120, 25});
    std::printf(
        "reparent type=%s before=%lld registered=%lld moved=%lld returned=%lld removed=%lld\n",
        systemButton ? "system-button" : "hit-test-visible", static_cast<long long>(before),
        static_cast<long long>(registered), static_cast<long long>(moved),
        static_cast<long long>(returned), static_cast<long long>(removed));
    if (before != HTCAPTION || registered != (systemButton ? HTMAXBUTTON : HTCLIENT) ||
        moved != HTCAPTION || returned != registered || removed != HTCAPTION)
        qFatal("Reparenting reference checks failed");
}

static void closeAndReopen() {
    QWidget window;
    QWidget title(&window);
    QWK::WidgetWindowAgent agent;
    agent.setup(&window);
    agent.setTitleBar(&title);
    window.setGeometry(100, 150, 400, 300);
    title.setGeometry(0, 0, 400, 48);
    for (int i = 0; i != 50; ++i) {
        window.show();
        QCoreApplication::processEvents();
        if (hit(window, {180, 26}) != HTCAPTION)
            qFatal("Caption failed after reopening");
        if (!window.close())
            qFatal("Window did not close");
        QCoreApplication::processEvents();
    }
    std::printf("reopen cycles=50 caption=HTCAPTION\n");
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    SetThreadAffinityMask(GetCurrentThread(), 1);
    reparentControl(false);
    reparentControl(true);
    closeAndReopen();
}
