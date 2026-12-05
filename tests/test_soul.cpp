#include <cmath>
#include <cstdio>
#include <string>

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
    // 角度靠近：偏航走最短路（跨 ±π）
    {
        float y = 3.0f, p = 0.5f;
        approachAngles(y, p, -3.0f, -0.5f, 1.f);
        CHECK(near(wrapPi(y), -3.0f, 1e-4f) && near(p, -0.5f));
        y = 3.0f;
        approachAngles(y, p, -3.0f, -0.5f, 0.5f);  // 走 0.283 而不是 -3
        CHECK(y > 3.0f && near(wrapPi(y - 3.0f), 0.1416f, 1e-3f));
        CHECK(near(wrapPi(7.f), 7.f - 6.2831853f, 1e-4f));
    }

    // 疾跑：水平翻倍，上升速度不变
    {
        Soul so;
        so.start({0, 64, 0});
        Settings st;
        st.speed = 10;
        st.maxDistance = 1000;
        Input in{0, -1, 0};
        in.sprint = true;
        so.step(Quat{}, in, 1.f, st);
        CHECK(near(so.position().z, -20.f));
        Soul up;
        up.start({0, 64, 0});
        Input v{0, 0, 1};
        v.sprint = true;
        up.step(Quat{}, v, 1.f, st);
        CHECK(near(up.position().y, 74.f));
    }
    // 疾跑锁存
    {
        SprintLatch l;
        CHECK(!l.update(false, false, true));
        CHECK(l.update(true, false, true));    // 往前推着按下
        CHECK(l.update(false, false, true));   // 松开键仍保持
        CHECK(!l.update(false, false, false));  // 不再往前 → 结束
        CHECK(!l.update(true, false, false));   // 没往前推时按下不算
        CHECK(!l.update(true, false, true));    // 一直按着不是新的按下
        CHECK(l.update(false, true, true));     // 游戏自己的疾跑状态
    }
    // /fc 指令解析
    {
        auto P = [](const char *s) { return parseFcCommand(s, std::char_traits<char>::length(s)); };
        CHECK(P("/fc").kind == FcCommand::Toggle);
        CHECK(P(" fc ").kind == FcCommand::Toggle);
        CHECK(P("/FC").kind == FcCommand::Toggle);
        CHECK(P("/fcx").kind == FcCommand::None);
        CHECK(P("/f").kind == FcCommand::None);
        CHECK(P("/say hi").kind == FcCommand::None);
        CHECK(P("/fc speed 20").kind == FcCommand::Speed && near(P("/fc speed 20").value, 20.f));
        CHECK(P("/fc Speed 2.5").kind == FcCommand::Speed && near(P("/fc Speed 2.5").value, 2.5f));
        CHECK(near(P("/fc speed 999").value, kMaxSpeed));
        CHECK(near(P("/fc speed 0.2").value, kMinSpeed));
        CHECK(P("/fc speed").kind == FcCommand::BadSpeed);
        CHECK(P("/fc speed abc").kind == FcCommand::BadSpeed);
        CHECK(P("/fc fly").kind == FcCommand::BadSpeed);
    }
    // 保持计时
    {
        HoldTimer h;
        CHECK(!h.update(false, 0.1f, 3.f));
        CHECK(h.update(true, 0.1f, 3.f));
        CHECK(h.update(false, 1.f, 3.f));
        CHECK(h.update(false, 1.5f, 3.f));
        CHECK(!h.update(false, 1.f, 3.f));
    }

    if (gFail) {
        std::printf("%d 项失败\n", gFail);
        return 1;
    }
    std::printf("全部通过\n");
    return 0;
}
