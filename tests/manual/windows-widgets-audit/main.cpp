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
    const QWK::WindowAgentBase::SystemButton roles[]{
        QWK::WindowAgentBase::WindowIcon, QWK::WindowAgentBase::Minimize,
        QWK::WindowAgentBase::Maximize, QWK::WindowAgentBase::Close};
    const int lefts[]{0, 240, 290, 350};
    QWK::WidgetWindowAgent agent;
    agent.setup(&managed);
    agent.setTitleBar(&titleManaged);
    for (int i = 0; i != 4; ++i) {
        auto *plainButton = new QPushButton(&titlePlain);
        auto *managedButton = new QPushButton(&titleManaged);
        plainButton->setGeometry(lefts[i], 0, 50, 48);
        managedButton->setGeometry(lefts[i], 0, 50, 48);
        agent.setSystemButton(roles[i], managedButton);
    }
    plain.setGeometry(100, 100, 400, 300);
    managed.setGeometry(100, 100, 400, 300);
    titlePlain.setGeometry(0, 0, 400, 48);
    titleManaged.setGeometry(0, 0, 400, 48);
    plain.show();
    managed.show();
    QCoreApplication::processEvents();

    auto grid = [&](const char *state) {
        quint64 hash = 14695981039346656037ULL;
        size_t samples = 0;
        for (int x : {0,   1,   2,   3,   7,   30,  49,  50,  150, 239,
                      242, 289, 290, 305, 339, 344, 374, 391, 397, 399}) {
            for (int y : {0, 1, 2, 3, 7, 12, 26, 47, 48, 120, 292, 299}) {
                hash ^= static_cast<quint64>(hit(managed, {x, y}));
                hash *= 1099511628211ULL;
                ++samples;
            }
        }
        std::printf("grid state=%s samples=%zu hash=%llu\n", state, samples,
                    static_cast<unsigned long long>(hash));
    };

    grid("normal");
    struct Scene {
        const char *name;
        QPoint point;
        LRESULT expected;
    };
    const Scene scenes[]{
        {"client",   {180, 120}, HTCLIENT   },
        {"caption",  {180, 26},  HTCAPTION  },
        {"maximize", {330, 26},  HTMAXBUTTON},
        {"close",    {370, 26},  HTCLOSE    }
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
            qFatal("Unexpected hit-test result in the timed scene");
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
    managed.setFixedWidth(400);
    QCoreApplication::processEvents();
    grid("fixed-width");
    managed.setFixedSize(400, 300);
    QCoreApplication::processEvents();
    grid("fixed-size");
    managed.setMinimumSize(0, 0);
    managed.setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    managed.showMaximized();
    QCoreApplication::processEvents();
    grid("maximized");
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
    sampleHitTests();
}
