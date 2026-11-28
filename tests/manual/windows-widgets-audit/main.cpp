#include <QWKWidgets/widgetwindowagent.h>
#include <QtCore/QAbstractNativeEventFilter>
#include <QtGui/QMouseEvent>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QWidget>
#include <windows.h>
#include <array>
#include <cstdio>
#include <cstdlib>

class CaptionButton : public QPushButton {
public:
    using QPushButton::QPushButton;

    struct Observation {
        int button = 0;
        int buttons = 0;
        unsigned calls = 0;
    };

    Observation press;
    Observation release;

private:
    void mousePressEvent(QMouseEvent *event) override {
        press = {int(event->button()), int(event->buttons()), press.calls + 1};
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        release = {int(event->button()), int(event->buttons()), release.calls + 1};
        event->accept();
    }
};

struct Transition {
    const char *name;
    int physicalButton;
    UINT clientDown;
    UINT clientUp;
    UINT nonClientDown;
    UINT nonClientUp;
    WPARAM clientFlag;
    WORD xButton;
    Qt::MouseButton expectedButton;
};

class PostedMessageTrace : public QAbstractNativeEventFilter {
public:
    HWND window{};
    UINT down{};
    UINT up{};
    WPARAM downParameter{};
    WPARAM upParameter{};
    unsigned downCount{};
    unsigned upCount{};

    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override {
        const auto *msg = static_cast<const MSG *>(message);
        if (msg && msg->hwnd == window) {
            if (msg->message == down) {
                downParameter = msg->wParam;
                ++downCount;
            }
            if (msg->message == up) {
                upParameter = msg->wParam;
                ++upCount;
            }
        }
        return false;
    }
};

static void compareDelivery(const Transition &transition, bool attached) {
    if ((GetAsyncKeyState(transition.physicalButton) & 0x8000) != 0)
        qFatal("A physical mouse button was pressed during the synthetic test");

    QWidget window;
    QWidget title(&window);
    CaptionButton button(&title);
    QWK::WidgetWindowAgent agent;
    if (attached) {
        agent.setup(&window);
        agent.setTitleBar(&title);
        agent.setSystemButton(QWK::WindowAgentBase::Maximize, &button);
    }
    window.setGeometry(100, 100, 400, 300);
    title.setGeometry(0, 0, 400, 42);
    button.setGeometry(290, 7, 70, 30);
    window.show();
    window.activateWindow();
    QCoreApplication::processEvents();
    const auto handle = reinterpret_cast<HWND>(window.winId());
    const double dpr = window.windowHandle()->devicePixelRatio();
    const POINT local{qRound(320 * dpr), qRound(20 * dpr)};
    POINT screen = local;
    if (!ClientToScreen(handle, &screen))
        qFatal("ClientToScreen failed");
    const auto clientPoint = MAKELPARAM(local.x, local.y);
    const auto screenPoint = MAKELPARAM(screen.x, screen.y);

    PostedMessageTrace trace;
    trace.window = handle;
    trace.down = transition.clientDown;
    trace.up = transition.clientUp;
    QCoreApplication::instance()->installNativeEventFilter(&trace);
    if (attached) {
        if (SendMessageW(handle, WM_NCHITTEST, 0, screenPoint) != HTMAXBUTTON)
            qFatal("The point must map to the native maximize button");
        const auto parameters = MAKEWPARAM(HTMAXBUTTON, transition.xButton);
        SendMessageW(handle, transition.nonClientDown, parameters, screenPoint);
        SendMessageW(handle, transition.nonClientUp, parameters, screenPoint);
    } else {
        PostMessageW(handle, transition.clientDown,
                     MAKEWPARAM(transition.clientFlag, transition.xButton), clientPoint);
        PostMessageW(handle, transition.clientUp, MAKEWPARAM(0, transition.xButton), clientPoint);
    }
    for (int i = 0; i != 3; ++i)
        QCoreApplication::processEvents();
    QCoreApplication::instance()->removeNativeEventFilter(&trace);
    std::printf("native name=%s agent=%d press=%u/%u release=%u/%u\n", transition.name, attached,
                unsigned(LOWORD(trace.downParameter)), trace.downCount,
                unsigned(LOWORD(trace.upParameter)), trace.upCount);
    std::printf("input name=%s agent=%d press=%d/%d/%u release=%d/%d/%u\n", transition.name,
                attached, button.press.button, button.press.buttons, button.press.calls,
                button.release.button, button.release.buttons, button.release.calls);
    if (trace.downCount != 1 || trace.upCount != 1 ||
        LOWORD(trace.downParameter) != transition.clientFlag || LOWORD(trace.upParameter) != 0 ||
        HIWORD(trace.downParameter) != transition.xButton ||
        HIWORD(trace.upParameter) != transition.xButton || button.press.calls != 1 ||
        button.release.calls != 1 || button.press.button != transition.expectedButton ||
        button.press.buttons != transition.expectedButton ||
        button.release.button != transition.expectedButton ||
        button.release.buttons != Qt::NoButton) {
        std::fprintf(stderr, "Incorrect transition for %s (agent %d)\n", transition.name, attached);
        std::exit(1);
    }
}

int main(int argc, char **argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    QApplication app(argc, argv);
    const Transition transitions[]{
        {"left",   VK_LBUTTON,  WM_LBUTTONDOWN, WM_LBUTTONUP, WM_NCLBUTTONDOWN, WM_NCLBUTTONUP,
         MK_LBUTTON,  0,        Qt::LeftButton  },
        {"right",  VK_RBUTTON,  WM_RBUTTONDOWN, WM_RBUTTONUP, WM_NCRBUTTONDOWN, WM_NCRBUTTONUP,
         MK_RBUTTON,  0,        Qt::RightButton },
        {"middle", VK_MBUTTON,  WM_MBUTTONDOWN, WM_MBUTTONUP, WM_NCMBUTTONDOWN, WM_NCMBUTTONUP,
         MK_MBUTTON,  0,        Qt::MiddleButton},
        {"x1",     VK_XBUTTON1, WM_XBUTTONDOWN, WM_XBUTTONUP, WM_NCXBUTTONDOWN, WM_NCXBUTTONUP,
         MK_XBUTTON1, XBUTTON1, Qt::XButton1    },
        {"x2",     VK_XBUTTON2, WM_XBUTTONDOWN, WM_XBUTTONUP, WM_NCXBUTTONDOWN, WM_NCXBUTTONUP,
         MK_XBUTTON2, XBUTTON2, Qt::XButton2    },
    };
    for (const Transition &transition : transitions) {
        compareDelivery(transition, false);
        compareDelivery(transition, true);
    }
}
