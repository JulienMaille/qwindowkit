#include <QWKWidgets/widgetwindowagent.h>
#include <QtCore/QElapsedTimer>
#include <QtGui/QMouseEvent>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QWidget>
#include <windows.h>
#include <array>
#include <cstdio>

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

    if (attached) {
        if (SendMessageW(handle, WM_NCHITTEST, 0, screenPoint) != HTMAXBUTTON)
            qFatal("The point must map to the native maximize button");
        const auto parameters = MAKEWPARAM(HTMAXBUTTON, transition.xButton);
        SendMessageW(handle, transition.nonClientDown, parameters, screenPoint);
        SendMessageW(handle, transition.nonClientUp, parameters, screenPoint);
    } else {
        SendMessageW(handle, transition.clientDown,
                     MAKEWPARAM(transition.clientFlag, transition.xButton), clientPoint);
        SendMessageW(handle, transition.clientUp, MAKEWPARAM(0, transition.xButton), clientPoint);
    }
    for (int i = 0; i != 3; ++i)
        QCoreApplication::processEvents();
    std::printf("input name=%s agent=%d press=%d/%d/%u release=%d/%d/%u\n", transition.name,
                attached, button.press.button, button.press.buttons, button.press.calls,
                button.release.button, button.release.buttons, button.release.calls);
    if (button.press.calls != 1 || button.release.calls != 1 ||
        button.press.button != transition.expectedButton ||
        button.release.button != transition.expectedButton ||
        button.release.buttons != Qt::NoButton)
        qFatal("Unexpected QWidget event delivery");
    if ((!attached || transition.expectedButton == Qt::LeftButton) &&
        button.press.buttons != transition.expectedButton)
        qFatal("The reference press must include the pressed button");
}

int main(int argc, char **argv) {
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
