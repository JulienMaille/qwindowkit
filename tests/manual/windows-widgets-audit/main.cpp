#include <QWKWidgets/widgetwindowagent.h>
#include <QtCore/QEventLoop>
#include <QtCore/QTimer>
#include <QtGui/QMouseEvent>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <thread>

using namespace std::chrono_literals;

struct DragTrace : QObject {
    int pressed{};
    int movedWithButton{};
    int released{};

    bool eventFilter(QObject *, QEvent *event) override {
        if (event->type() == QEvent::MouseButtonPress) {
            ++pressed;
        } else if (event->type() == QEvent::MouseButtonRelease) {
            ++released;
        } else if (event->type() == QEvent::MouseMove &&
                   static_cast<QMouseEvent *>(event)->buttons().testFlag(Qt::LeftButton)) {
            ++movedWithButton;
        }
        return false;
    }
};

static INPUT mouseInput(DWORD flags, LONG x = 0, LONG y = 0) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = flags;
    input.mi.dx = x;
    input.mi.dy = y;
    return input;
}

static INPUT absoluteMove(LONG x, LONG y) {
    const int x0 = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int y0 = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    return mouseInput(MOUSEEVENTF_MOVE | MOUSEEVENTF_MOVE_NOCOALESCE | MOUSEEVENTF_ABSOLUTE |
                          MOUSEEVENTF_VIRTUALDESK,
                      MulDiv(x - x0, 65535, width - 1), MulDiv(y - y0, 65535, height - 1));
}

static bool probe(bool shortDrag) {
    QWidget window;
    QWidget titleBar(&window);
    QWK::WidgetWindowAgent agent;
    if (!agent.setup(&window))
        return false;
    agent.setTitleBar(&titleBar);
    window.setGeometry(200, 180, 480, 320);
    titleBar.setGeometry(0, 0, 480, 48);
    window.show();
    window.raise();
    window.activateWindow();
    QCoreApplication::processEvents();

    const HWND handle = reinterpret_cast<HWND>(window.winId());
    SetForegroundWindow(handle);
    POINT origin{240, 24};
    if (!ClientToScreen(handle, &origin))
        return false;
    SetCursorPos(origin.x, origin.y);
    QCoreApplication::processEvents();
    const bool active = GetForegroundWindow() == handle && WindowFromPoint(origin) == handle;
    if (!active) {
        std::fprintf(stderr, "The test window does not own the foreground input point.\n");
        return false;
    }
    RECT before{};
    RECT observed{};
    if (!GetWindowRect(handle, &before))
        return false;

    DragTrace trace;
    window.windowHandle()->installEventFilter(&trace);
    QEventLoop loop;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog, &QTimer::timeout, &loop, &QEventLoop::quit);
    watchdog.start(1100);
    unsigned sent = 0;
    std::thread inputThread([&]() {
        std::this_thread::sleep_for(50ms);
        INPUT down = mouseInput(MOUSEEVENTF_LEFTDOWN);
        sent += SendInput(1, &down, sizeof(INPUT));
        std::this_thread::sleep_for(100ms);
        INPUT movement = absoluteMove(origin.x + 40, origin.y + 30);
        INPUT up = mouseInput(MOUSEEVENTF_LEFTUP);
        if (shortDrag) {
            INPUT sequence[]{movement, up};
            sent += SendInput(2, sequence, sizeof(INPUT));
        } else {
            sent += SendInput(1, &movement, sizeof(INPUT));
            std::this_thread::sleep_for(150ms);
            INPUT secondMove = absoluteMove(origin.x + 80, origin.y + 60);
            sent += SendInput(1, &secondMove, sizeof(INPUT));
            std::this_thread::sleep_for(100ms);
            sent += SendInput(1, &up, sizeof(INPUT));
        }
        std::this_thread::sleep_for(200ms);
        GetWindowRect(handle, &observed);
        PostMessageW(handle, WM_CANCELMODE, 0, 0);
    });
    loop.exec();
    inputThread.join();
    std::printf(
        "drag mode=%s native_inputs=%u dx=%ld dy=%ld qt_press=%d qt_drag=%d qt_release=%d\n",
        shortDrag ? "one-move" : "two-moves", sent, observed.left - before.left,
        observed.top - before.top, trace.pressed, trace.movedWithButton, trace.released);
    return sent == (shortDrag ? 3U : 4U) && observed.right > observed.left;
}

int main(int argc, char **argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QApplication app(argc, argv);
    std::printf("qt_context_forced=%s\n", argc > 1 ? argv[1] : "unknown");
    return probe(true) && probe(false) ? 0 : 1;
}
