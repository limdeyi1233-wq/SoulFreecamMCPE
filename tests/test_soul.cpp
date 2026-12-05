#include <cmath>
#include <cstdio>

#include "SoulLogic.h"

using namespace soul;

static int gFail = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);   \
            ++gFail;                                                      \
        }                                                                 \
    } while (0)

static bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) < eps; }

int main() {
    // 单位四元数：前方 = (0,0,-1)
    {
        const Vec3 f = forwardOf(Quat{});
        CHECK(near(f.x, 0) && near(f.y, 0) && near(f.z, -1));
    }
    // 绕 Y 轴转 90°：(0,0,-1) -> (-1,0,0)
    {
        const float s = std::sqrt(0.5f);
        const Vec3 f = forwardOf(Quat{0, s, 0, s});
        CHECK(near(f.x, -1) && near(f.y, 0) && near(f.z, 0));
    }
    // 没开时 step 不动
    {
        Soul so;
        const Vec3 p = so.step(Quat{}, Input{0, -1, 0}, 1.f, Settings{});
        CHECK(!so.active() && near(p.z, 0));
    }
    // 向前飞 1 秒 = speed 格
    {
        Soul so;
        so.start({10, 64, 10});
        Settings st;
        st.speed = 8;
        const Vec3 p = so.step(Quat{}, Input{0, -1, 0}, 1.f, st);
        CHECK(near(p.x, 10) && near(p.y, 64) && near(p.z, 2));
    }
    // 前+上 归一化：总位移仍为 speed*dt
    {
        Soul so;
        so.start({0, 64, 0});
        Settings st;
        st.speed = 10;
        so.step(Quat{}, Input{0, -1, 1}, 0.5f, st);
        CHECK(near(so.distance(), 5.f, 1e-3f));
    }
    // 半径拴绳
    {
        Soul so;
        so.start({0, 64, 0});
        Settings st;
        st.speed = 100;
        st.maxDistance = 16;
        for (int i = 0; i < 10; ++i) so.step(Quat{}, Input{0, 0, 1}, 1.f, st);
        CHECK(near(so.distance(), 16.f, 1e-3f));
        CHECK(near(so.position().y, 80.f, 1e-3f));
    }
    // 摇杆推一半 = 半速；视角转 90° 后前进方向跟着转，竖直不受视角影响
    {
        Soul so;
        so.start({0, 64, 0});
        Settings st;
        st.speed = 10;
        const float r = std::sqrt(0.5f);
        so.step(Quat{0, r, 0, r}, Input{0, -0.5f, 0}, 1.f, st);
        CHECK(near(so.position().x, -5.f, 1e-3f) && near(so.position().z, 0.f, 1e-3f));
        so.step(Quat{0, r, 0, r}, Input{0, 0, -1}, 0.5f, st);
        CHECK(near(so.position().y, 59.f, 1e-3f));
    }
    // 关掉后保持 inactive
    {
        Soul so;
        so.start({1, 2, 3});
        so.stop();
        CHECK(!so.active());
    }
    // 校验器：30 帧稳定才通过；跳变/换相机/非法值都重来
    {
        PosValidator v;
        int cam = 0;
        for (int i = 0; i < 29; ++i) v.feed(&cam, {100.f + i * 0.1f, 70, -50});
        CHECK(!v.ok());
        v.feed(&cam, {103, 70, -50});
        CHECK(v.ok());
        v.feed(&cam, {500, 70, -50});  // 一帧跳 397 格
        CHECK(!v.ok());
        v.reset();
        for (int i = 0; i < 40; ++i) v.feed(&cam, {0, 0, 0});  // 全零不算
        CHECK(!v.ok());
        int cam2 = 0;
        for (int i = 0; i < 40; ++i) v.feed(&cam, {5, 70, 5});
        v.feed(&cam2, {5, 70, 5});
        CHECK(!v.ok());
        float nan = std::nanf("");
        v.reset();
        for (int i = 0; i < 40; ++i) v.feed(&cam, {nan, 70, 5});
        CHECK(!v.ok());
    }

    // 飞回：几帧内到达身体，到达后 inactive；途中不响应移动输入
    {
        Soul so;
        so.start({0, 64, 0});
        Settings st;
        st.speed = 10;
        so.step(Quat{}, Input{0, -1, 0}, 2.f, st);  // 飞到 z=-20
        so.beginReturn();
        CHECK(so.returning() && so.active());
        const Vec3 before = so.position();
        so.step(Quat{}, Input{0, -1, 0}, 1.f, st);
        CHECK(near(so.position().z, before.z));
        const Vec3 body{0, 64, 0};
        bool arrived = false;
        int frames = 0;
        float lastD = 1e9f;
        bool monotonic = true;
        while (!arrived && frames < 1000) {
            arrived = so.stepReturn(body, 1.f / 60.f);
            const float d = length(so.position() - body);
            if (d > lastD + 1e-5f) monotonic = false;
            lastD = d;
            ++frames;
        }
        CHECK(arrived && !so.active() && !so.returning());
        CHECK(monotonic);
        CHECK(frames <= 91);  // maxTime 1.5s
        CHECK(near(so.position().z, 0.f));
    }
    // 飞回途中身体移动：追着新位置走
    {
        Soul so;
        so.start({0, 64, 0});
        so.step(Quat{}, Input{0, -1, 0}, 1.f, Settings{});
        so.beginReturn();
        for (int i = 0; i < 5; ++i) so.stepReturn({0, 64, 0}, 1.f / 60.f);
        bool arrived = false;
        for (int i = 0; i < 200 && !arrived; ++i) arrived = so.stepReturn({3, 60, 1}, 1.f / 60.f);
        CHECK(arrived && near(so.position().x, 3) && near(so.position().y, 60));
    }
    // 飞回途中取消：继续自由飞
    {
        Soul so;
        so.start({0, 64, 0});
        so.step(Quat{}, Input{0, -1, 0}, 1.f, Settings{});
        so.beginReturn();
        so.stepReturn({0, 64, 0}, 1.f / 60.f);
        so.cancelReturn();
        CHECK(so.active() && !so.returning());
        const float z = so.position().z;
        so.step(Quat{}, Input{0, -1, 0}, 0.5f, Settings{});
        CHECK(so.position().z < z);
    }
    // 超时直接贴回去
    {
        Soul so;
        so.start({0, 64, 0});
        Settings st;
        st.speed = 1000;
        st.maxDistance = 1000;
        so.step(Quat{}, Input{0, -1, 0}, 1.f, st);
        so.beginReturn();
        ReturnSettings r;
        r.rate = 0.01f;
        r.minSpeed = 0.01f;
        bool arrived = false;
        for (int i = 0; i < 100 && !arrived; ++i) arrived = so.stepReturn({0, 64, 0}, 0.1f, r);
        CHECK(arrived && near(so.position().z, 0.f));
    }
    // BodyTracker：忽略我们自己写的值；记录偏离
    {
        BodyTracker b;
        const Vec3 ours{100, 70, 100};
        b.observe(ours, ours);
        CHECK(!b.valid());
        b.observe({0, 65.6f, 0}, ours);
        CHECK(b.valid() && near(b.drift(), 0.f));
        b.observe({0, 65.6f, 2}, ours);
        CHECK(near(b.drift(), 2.f) && near(b.maxDrift(), 2.f));
        b.observe({0, 65.6f, 1}, ours);
        CHECK(near(b.drift(), 1.f) && near(b.maxDrift(), 2.f));
        b.observe({0, 0, 0}, ours);  // 非法值忽略
        CHECK(near(b.last().z, 1.f));
    }

    if (gFail) {
        std::printf("%d 项失败\n", gFail);
        return 1;
    }
    std::printf("全部通过\n");
    return 0;
}
