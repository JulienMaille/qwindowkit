#include <QWKWidgets/widgetwindowagent.h>
#include <QtCore/QAbstractNativeEventFilter>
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

struct HitTarget {
    HWND handle;
    LPARAM positions[2];
};

static HitTarget targetFor(QWidget &window, QPoint point) {
    const auto handle = reinterpret_cast<HWND>(window.winId());
    const double dpr = window.windowHandle()->devicePixelRatio();
    HitTarget target{handle, {}};
    for (int index = 0; index != 2; ++index) {
        POINT screen{qRound((point.x() + index) * dpr), qRound(point.y() * dpr)};
        if (!ClientToScreen(handle, &screen))
            qFatal("ClientToScreen failed");
        target.positions[index] = MAKELPARAM(screen.x, screen.y);
    }
    return target;
}

static void sampleHitTests() {
    QWidget plain;
    QWidget managed;
    QWidget titlePlain(&plain);
    QWidget titleManaged(&managed);
    QPushButton buttonPlain(QStringLiteral("Maximize"), &titlePlain);
    QPushButton buttonManaged(QStringLiteral("Maximize"), &titleManaged);
    QWK::WidgetWindowAgent agent;
    agent.setup(&managed);
    agent.setTitleBar(&titleManaged);
    agent.setSystemButton(QWK::WindowAgentBase::Maximize, &buttonManaged);
    plain.setGeometry(100, 100, 400, 300);
    managed.setGeometry(100, 100, 400, 300);
    titlePlain.setGeometry(0, 0, 400, 48);
    titleManaged.setGeometry(0, 0, 400, 48);
    buttonPlain.setGeometry(290, 10, 100, 32);
    buttonManaged.setGeometry(290, 10, 100, 32);
    plain.show();
    managed.show();
    QCoreApplication::processEvents();

    struct Scene {
        const char *name;
        QPoint point;
        LRESULT expected;
    };
    const Scene scenes[]{
        {"client",   {180, 120}, HTCLIENT   },
        {"caption",  {180, 26},  HTCAPTION  },
        {"maximize", {330, 26},  HTMAXBUTTON}
    };
    std::vector<qint64> times(50000);
    for (const Scene &scene : scenes) {
        const HitTarget targets[]{targetFor(plain, scene.point), targetFor(managed, scene.point)};
        if (SendMessageW(targets[1].handle, WM_NCHITTEST, 0, targets[1].positions[0]) !=
            scene.expected) {
            std::printf("scene=%s invalid-hit actual=%lld expected=%lld\n", scene.name,
                        static_cast<long long>(SendMessageW(targets[1].handle, WM_NCHITTEST, 0,
                                                            targets[1].positions[0])),
                        static_cast<long long>(scene.expected));
            continue;
        }
        std::array<std::array<qint64, 5>, 2> p50{};
        std::array<std::array<qint64, 5>, 2> p95{};
        for (int run = 0; run < 5; ++run) {
            for (int mode = 0; mode < 2; ++mode) {
                const int variant = (run + mode) % 2;
                const auto &target = targets[variant];
                for (int sample = 0; sample < 1000; ++sample)
                    SendMessageW(target.handle, WM_NCHITTEST, 0, target.positions[sample % 2]);
                for (size_t sample = 0; sample < times.size(); ++sample) {
                    QElapsedTimer timer;
                    timer.start();
                    SendMessageW(target.handle, WM_NCHITTEST, 0, target.positions[sample % 2]);
                    times[sample] = timer.nsecsElapsed();
                }
                std::sort(times.begin(), times.end());
                p50[variant][run] = times[(times.size() - 1) / 2];
                p95[variant][run] = times[(times.size() - 1) * 95 / 100];
            }
        }
        for (int variant = 0; variant < 2; ++variant) {
            std::sort(p50[variant].begin(), p50[variant].end());
            std::sort(p95[variant].begin(), p95[variant].end());
            std::printf("scene=%s agent=%d p50_ns=%lld p95_ns=%lld n=%zu runs=5\n", scene.name,
                        variant, static_cast<long long>(p50[variant][2]),
                        static_cast<long long>(p95[variant][2]), times.size());
        }
    }
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    if (argc != 3)
        return 3;
    const bool borders = std::strcmp(argv[1], "ON") == 0;
    const bool fixCaption = std::strcmp(argv[2], "caption") == 0;
    const bool fixNested = std::strcmp(argv[2], "nested") == 0;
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
    if (borders)
        sampleHitTests();
    if (unconstrained != HTCAPTION)
        return 1;
    const auto expected = (borders || fixCaption) ? HTCAPTION : HTCLIENT;
    if (width != expected || height != expected)
        return 2;
    if (filter.calls != 1 || (EqualRect(&baseline, &nested) != 0) != fixNested)
        return 4;
    return 0;
}
