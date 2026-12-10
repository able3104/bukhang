// 3차원 드론 시뮬레이션 — 「드론 군집 기반 부산 흑상어 '부캉이'의 바다 귀환」
// 씬 1: 좁은 수로에서 유영하는 부캉이
//   - 수로 경계: 드론(광원)이 양옆으로 일렬로 늘어서서 좁은 수로를 만든다
//   - 부캉이: 별도의 드론 무리가 상어의 입체 형상(상대 좌표 오프셋)을 이루고,
//            θ(s) = A·sin(ωt − k·s) 파동으로 작은 진폭의 조심스러운 유영을 한다
// 표현: 드론 한 대 = 광원 하나(빛 번짐 빌보드, 가산 블렌딩) · 바닥은 퐁 반사 셰이더(GLSL)
#include <windows.h>
#include <GL/glew.h>       // GLEW 는 gl.h 보다 먼저 포함해야 한다
#include <GL/freeglut.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <map>
#include <string>
#include <vector>
using namespace std;

// ───────────── 셰이더 함수 불러오기 (GLEW) ─────────────
// 창(OpenGL 컨텍스트)을 만든 뒤 glewInit() 을 한 번 부르면 glCreateShader 등 2.0 이상 함수를 바로 쓸 수 있다
void loadGL() {
    GLenum err = glewInit();
    if (err != GLEW_OK) {
        std::printf("GLEW 초기화 실패: %s\n", (const char*)glewGetErrorString(err));
        std::exit(1);
    }
    if (!GLEW_VERSION_2_0) {
        std::printf("이 그래픽 드라이버는 OpenGL 2.0(GLSL 셰이더)을 지원하지 않음\n");
        std::exit(1);
    }
    std::printf("GLEW %s · OpenGL %s\n", (const char*)glewGetString(GLEW_VERSION), (const char*)glGetString(GL_VERSION));
}

// ───────────── 벡터 · 보간 ─────────────
struct V3 {
    float x = 0, y = 0, z = 0;
    V3() {}
    V3(float a, float b, float c) : x(a), y(b), z(c) {}
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float len(V3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
V3 norm(V3 a) { float l = len(a); return l > 1e-6f ? a * (1 / l) : V3(1, 0, 0); }

struct Col { float r = 1, g = 1, b = 1; };

const float PI = 3.14159265f;
float clamp01(float u) { return u < 0 ? 0 : (u > 1 ? 1 : u); }
// 이징 3u² − 2u³ : 출발과 도착을 부드럽게
float smooth(float u) { u = clamp01(u); return u * u * (3 - 2 * u); }
V3 lerp(V3 a, V3 b, float t) { return a + (b - a) * t; }

// ───────────── 장면 상수 ─────────────
const float CH_LEN = 26.0f;        // 수로 길이 (x: −13 ~ 13)
const float CH_HALF = 1.6f;        // 수로 반폭 (z: −1.6 ~ 1.6) — 좁은 수로
const float BED_Y = -1.5f;         // 바닥 높이(예전 수로 바닥 높이)
const float LINE_Y = 0.45f;        // 경계 드론 높이
const float LINE_GAP = 0.5f;       // 경계 드론 간격
const float SHARK_Y = -0.55f;      // 부캉이 척추 높이(수면 아래, 등지느러미만 수면 위로)
const float SHARK_L = 4.0f;        // 부캉이 몸길이(머리 끝 ~ 꼬리지느러미 끝)

// 씬 1 유영 파동 매개변수
float waveA = 0.50f;               // 기준 진폭 A (라디안, 꼬리 쪽 최대 굽힘각) — [ ] 키로 조절
float waveK = 2 * PI / 3.6f;       // 파수 k (파장 3.6 — 몸길이에 파동이 약 한 번)

// ───────────── 유영 리듬 (힘 e 의 키프레임) ─────────────
// 부캉이가 내는 힘 e(0~1)를 시각별 키프레임으로 정하고, 그 사이는 이징 보간한다.
// 꼬리 치는 빈도 · 진폭 · 전진 속도가 모두 e 를 따른다
// 씬 1(30초): 제자리 유영 → 조심 → 멈칫 → 돌진 → 활주 → 회오리로 사라짐
const float SWIM_GO = 13.0f;       // 이때부터 전진(그 전 10.5 ~ 13초는 제자리에서 헤엄)
struct Key { float t, e; };
const Key RHYTHM[] = {
    {0.0f, 0.00f}, {10.5f, 0.00f},
    {12.0f, 0.28f},                                  // 제자리 유영 — 꼬리를 풀며 기지개
    {14.0f, 0.35f}, {17.0f, 0.35f},                  // 조심스럽게 전진
    {17.7f, 0.04f},                                  // 멈칫 — 거의 멈춘다
    {18.5f, 0.04f}, {18.8f, 0.45f}, {19.2f, 0.04f},  // 꼬리를 한 번 움찔
    {19.9f, 0.04f}, {20.4f, 1.00f}, {22.6f, 1.00f},  // 돌진 — 꼬리를 세게 친다
    {23.6f, 0.15f}, {25.0f, 0.15f},                  // 활주 — 꼬리를 멈추고 미끄러진다
    {26.5f, 0.35f}, {30.0f, 0.35f},                  // 회오리로 사라지는 동안 천천히
    // 씬 2(30 ~ 60초): 회오리로 다시 나타나 관람객 아래를 헤엄친다
    {30.5f, 0.00f}, {38.6f, 0.00f},
    {39.6f, 0.25f}, {41.0f, 0.35f}, {46.5f, 0.35f},  // 관람객 아래를 천천히
    {47.2f, 1.00f}, {49.5f, 1.00f},                  // 돌진 — 관람객이 들썩이고 휴대폰 불빛
    {50.6f, 0.15f}, {52.5f, 0.15f},                  // 활주
    {53.5f, 0.35f}, {60.0f, 0.35f},
    // 씬 3(60 ~ 90초): 다시 나타나 경계 드론의 빛 안내를 받으며 출구로 나아간다(망설임 없이)
    {60.5f, 0.00f}, {68.6f, 0.00f},
    {69.6f, 0.30f}, {71.0f, 0.60f}, {78.0f, 0.60f},  // 빛을 따라 힘차게
    {79.0f, 1.00f}, {82.0f, 1.00f},                  // 출구가 보이자 돌진
    {83.0f, 0.60f}, {90.0f, 0.60f},
    // 씬 4(90초 ~): 넓은 바다 — 큰 진폭으로 자유롭게, 몇 번 힘차게 돌진
    {92.0f, 0.70f}, {97.0f, 0.70f},
    {98.0f, 1.00f}, {101.0f, 1.00f},                 // 해방감 — 첫 돌진
    {102.5f, 0.50f}, {108.0f, 0.60f},
    {109.0f, 1.00f}, {112.0f, 1.00f},                // 두 번째 돌진
    {113.5f, 0.55f}, {999.0f, 0.55f},
};
const float VANISH_T = 25.0f;      // 씬 1: 사라지는 회오리 시작(꼬리부터)
const float S2_T = 30.0f;          // 씬 2 시작
const float S2_APPEAR = 31.0f;     // 씬 2: 부캉이가 회오리로 다시 모이기 시작
const float S2_GO = 40.5f;         // 씬 2: 전진 시작
const float S2_VANISH = 55.0f;     // 씬 2: 사라지는 회오리 시작
const float S2_CHEER = 38.0f;      // 씬 2: 관람객 환호 시작(부캉이와 함께 모습을 갖추자마자)
const float S2_CROWD_DUR = 6.4f;   // 씬 2: 관람객이 모이는 시간(부캉이 회오리와 같은 때)
const float S2_BREACH = 50.6f;     // 씬 2: 부캉이가 관람객 앞에서 물 위로 뛰어오름(화답)
const float BREACH_D = 2.0f;       // 뛰어오르기 길이(초)
const float BREACH_H = 2.6f;       // 뛰어오르는 높이
const float S2_STICK = 37.2f;      // 씬 2: 휴대폰 불빛이 응원봉처럼 부캉이 색으로 맞춰짐
const float S2_X0 = -7.0f;         // 씬 2: 부캉이가 다시 나타나는 자리(머리 x)
const float S3_T = 60.0f;          // 씬 3 시작
const float S3_APPEAR = 61.0f;     // 씬 3: 부캉이가 회오리로 다시 모이기 시작
const float S3_GO = 70.0f;         // 씬 3: 전진 시작
const float S3_X0 = 4.0f;          // 씬 3: 다시 나타나는 자리(머리 x) — 84초 무렵 출구를 빠져나가 바다로
const float S3_GUIDE = 62.0f;      // 씬 3: 경계 드론 빛 안내 시작
const float S4_T = 90.0f;          // 씬 4 시작: 넓은 바다에서 자유 유영 · 수로 해산
const float S4_DISBAND = 90.5f;    // 씬 4: 경계 드론 해산 시작(출구 쪽부터)
const float SHOW_END = 120.0f;     // 쇼 끝: 120초가 되면 모든 움직임이 멈춘다

// 부캉이가 앞으로 나아가는 구간
bool canMove(float t) { return (t >= SWIM_GO && t < S2_T) || (t >= S2_GO && t < S3_T) || t >= S3_GO; }
float effortAt(float t) {
    const int n = sizeof(RHYTHM) / sizeof(RHYTHM[0]);
    for (int i = 0; i + 1 < n; i++)
        if (t < RHYTHM[i + 1].t) {
            float u = (t - RHYTHM[i].t) / (RHYTHM[i + 1].t - RHYTHM[i].t);
            return RHYTHM[i].e + (RHYTHM[i + 1].e - RHYTHM[i].e) * (u * u * (3 - 2 * u));
        }
    return RHYTHM[n - 1].e;
}

// 유영 상태: 시간에 따라 적분한다(빈도 · 속도가 변하므로 ωt 대신 위상을 누적)
float swimPhase = 0;     // 파동 위상 φ = ∫ω dt
float swimV = 0;         // 전진 속도(관성 있음)
float curA = 0;          // 현재 진폭
float effort = 0;        // 현재 힘 e

// ───────────── 드론 ─────────────
enum Role { R_LINE, R_SHARK, R_CROWD, R_WEED, R_CORAL, R_FISH, R_BUBBLE };   // R_WEED 부터는 바닷속 배경
enum Part { P_BODY, P_HEAD, P_PHONE, P_ARM };

struct Drone {
    Role role;
    V3 pos, start;        // 현재 위치 · 이동 시작 위치
    V3 off;               // R_LINE: 경계 위치 / R_SHARK: (s, u, v) = 척추 거리 · 옆 · 위 오프셋
    Col led;              // LED 색
    float bright = 0;     // 현재 LED 밝기
    float t0 = 0, dur = 1;// 집결 비행 시작 시각 · 걸리는 시간
    float phase = 0;      // 프로펠러 · 반짝임 위상
    float size = 1;       // 빛 번짐 크기 배율
    // 소용돌이 집결(부캉이 드론): 회오리 고리 위 자리 · 나선 시작 시각 · 걸리는 시간
    float phi0 = 0, ringR = 0, ringY = 0;
    float tS = 0, sDur = 1;
    bool captured = false;  // 나선 시작 때 (고리 위치 − 목표) 오프셋을 한 번 잡아 둔다
    float tE = 1e9f, eDur = 1;  // 사라지는 회오리 시작 시각 · 걸리는 시간
    V3 off0;
    int pid = -1;         // R_CROWD: 몇 번째 관람객인지
    Part part = P_BODY;   // R_CROWD: 몸 · 머리 · 휴대폰
};

std::vector<Drone> drones;
float simTime = 0, speed = 1;
bool paused = false, follow = true;
std::mt19937 rng;
float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); }

// ───────────── 부캉이 형상 데이터 (상대 좌표 오프셋) ─────────────
// 몸통 단면 반지름: 둥근 주둥이 → 0.3 지점에서 가장 굵고 → 꼬리자루로 가늘어진다
const float BODY_END = 3.0f;       // 꼬리자루(여기부터 꼬리지느러미)
const float RW = 0.42f, RH = 0.36f;// 최대 반폭 · 반높이
float bodyProfile(float s) {
    float x = clamp01(s / BODY_END);
    if (x < 0.3f) return std::sqrt(x / 0.3f) * 0.92f + 0.08f * (x / 0.3f);
    return 1 - 0.82f * std::pow((x - 0.3f) / 0.7f, 1.4f);
}

const Col C_BACK{0.22f, 0.42f, 0.95f};   // 등: 짙은 청색
const Col C_BELLY{0.80f, 0.88f, 1.00f};  // 배: 흰빛
const Col C_FIN{0.15f, 0.30f, 0.85f};    // 지느러미
const Col C_TIP{0.05f, 0.07f, 0.20f};    // 흑상어 지느러미 끝(검은 끝 — 아주 어둡게)
const Col C_EYE{1.0f, 1.0f, 1.0f};
const Col C_LINE{1.0f, 0.78f, 0.42f};    // 수로 경계: 따뜻한 가로등 빛

struct SharkPt { V3 off; Col c; };

std::vector<SharkPt> buildSharkShape() {
    std::vector<SharkPt> pts;
    auto add = [&](float s, float u, float v, Col c) { pts.push_back({V3(s, u, v), c}); };

    // 몸통: 척추를 따라 단면 타원 고리를 놓는다(둘레 0.26 마다 한 대)
    const int STATIONS = 15;
    for (int k = 0; k < STATIONS; k++) {
        float s = 0.10f + k * (BODY_END - 0.10f) / (STATIONS - 1);
        float p = bodyProfile(s);
        float rw = RW * p, rh = RH * p * (s < 0.6f ? 0.85f : 1.0f);   // 머리는 조금 납작
        float circ = PI * (rw + rh);
        int n = max(3, (int)std::round(circ / 0.26f));
        if (k == 0) n = 1;                                               // 주둥이 끝은 한 대
        for (int i = 0; i < n; i++) {
            float a = 2 * PI * (i + 0.5f * (k % 2)) / n + PI / 2;        // 고리마다 엇갈려 배치
            if (n == 1) a = 0;
            float u = rw * std::cos(a), v = rh * std::sin(a);
            if (n == 1) { u = 0; v = 0; }
            add(s, u, v, v > -0.05f * p ? C_BACK : C_BELLY);
        }
    }
    float top = RH * bodyProfile(1.3f);
    // 제1등지느러미: 뒤로 젖혀진 삼각형 — 꼭짓점이 수면 위로 나온다
    {
        V3 a(1.05f, 0, top), apex(1.62f, 0, top + 0.62f), b(1.85f, 0, top - 0.02f);
        for (int i = 1; i <= 3; i++) { V3 p = lerp(a, apex, i / 4.0f); add(p.x, 0, p.z, C_FIN); }
        add(apex.x, 0, apex.z, C_TIP);
        for (int i = 1; i <= 2; i++) { V3 p = lerp(apex, b, i / 3.0f); add(p.x, 0, p.z, i == 1 ? C_TIP : C_FIN); }
        add(1.45f, 0, top + 0.22f, C_FIN);
    }
    // 제2등지느러미(작게)
    add(2.45f, 0, RH * bodyProfile(2.45f) + 0.16f, C_TIP);
    // 가슴지느러미: 좌우로 아래·뒤쪽을 향해 뻗는다
    for (int side = -1; side <= 1; side += 2) {
        float r0 = RW * bodyProfile(1.0f);
        add(1.05f, side * (r0 + 0.22f), -0.20f, C_FIN);
        add(1.25f, side * (r0 + 0.45f), -0.30f, C_FIN);
        add(1.45f, side * (r0 + 0.66f), -0.40f, C_TIP);
        add(1.38f, side * (r0 + 0.25f), -0.28f, C_FIN);
    }
    // 배지느러미(작게)
    for (int side = -1; side <= 1; side += 2) add(2.3f, side * 0.22f, -0.26f, C_FIN);
    // 꼬리지느러미: 위 엽이 크고 아래 엽이 작은 상어 꼬리
    {
        V3 root(3.0f, 0, 0.02f), upTip(3.9f, 0, 0.88f), loTip(3.6f, 0, -0.48f), notch(3.55f, 0, 0.08f);
        for (int i = 1; i <= 4; i++) { V3 p = lerp(root + V3(0, 0, 0.08f), upTip, i / 4.0f); add(p.x, 0, p.z, i == 4 ? C_TIP : C_FIN); }
        for (int i = 1; i <= 2; i++) { V3 p = lerp(upTip, notch, i / 3.0f); add(p.x, 0, p.z, C_FIN); }
        add(notch.x, 0, notch.z, C_FIN);
        for (int i = 1; i <= 2; i++) { V3 p = lerp(root - V3(0, 0, 0.06f), loTip, i / 2.0f); add(p.x, 0, p.z, i == 2 ? C_TIP : C_FIN); }
        add(3.45f, 0, -0.18f, C_FIN);
    }
    // 눈
    for (int side = -1; side <= 1; side += 2) add(0.42f, side * RW * bodyProfile(0.42f) * 0.98f, 0.06f, C_EYE);
    return pts;
}

// ───────────── 부캉이 유영 파동 (척추 운동학) ─────────────
// 척추를 머리(s=0)부터 꼬리(s=L)까지 잘게 나누고, 각 마디의 굽힘각
//   θ(s) = A · env(s) · sin(ωt − k·s)   (env: 머리는 거의 안 흔들리고 꼬리로 갈수록 커짐)
// 을 머리 쪽부터 차례로 적분해 척추 곡선을 만든다. 평균 옆 변위를 빼서 머리도 살짝 흔들리게 한다.
const int SPINE_N = 80;
V3 spineP[SPINE_N + 1], spineT[SPINE_N + 1];   // 척추 위치 · 꼬리 방향 접선
const float HEAD_X0 = -6.5f;   // 형상을 갖추는 자리(머리 x)
float headX = HEAD_X0;

void resetSwim() {
    swimPhase = 0; swimV = 0; effort = 0; headX = HEAD_X0;
    curA = waveA * 0.35f;
}

// 한 프레임 유영 상태 적분
void integrateSwim(float t, float dt) {
    effort = effortAt(t);
    float freq = 0.35f + 0.95f * effort;               // 꼬리 치는 빈도(Hz): 0.35 ~ 1.3
    float targetA = waveA * (0.35f + 0.90f * effort);  // 힘이 셀수록 크게 휜다
    // 씬 4: 넓은 바다 — 진폭을 수로의 1.6배까지 키운다(제안서: 씬 1 작은 진폭 ↔ 씬 4 큰 진폭)
    targetA *= 1 + 0.6f * smooth((t - S4_T) / 4.0f);
    curA += (targetA - curA) * std::min(1.0f, 3.0f * dt);
    swimPhase += 2 * PI * freq * dt;
    // 전진 속도: 힘을 내면 빠르게 붙고(2.0), 힘을 빼면 천천히 줄어든다(0.6) → 돌진 뒤 미끄러짐
    float targetV = canMove(t) ? 0.08f + 0.95f * effort : 0.0f;
    swimV += (targetV - swimV) * std::min(1.0f, (targetV > swimV ? 2.0f : 0.6f) * dt);
    headX += swimV * dt;   // 씬 4 도 +x 쪽으로 곧게
}

void updateSpine() {
    float ds = SHARK_L / SPINE_N;
    float z[SPINE_N + 1], x[SPINE_N + 1], theta[SPINE_N + 1];
    for (int i = 0; i <= SPINE_N; i++) {
        float s = i * ds;
        float env = 0.30f + 0.70f * (s / SHARK_L);   // 머리부터 몸 전체가 함께 휜다
        theta[i] = curA * env * std::sin(swimPhase - waveK * s);
    }
    x[0] = 0; z[0] = 0;
    for (int i = 1; i <= SPINE_N; i++) {
        float th = 0.5f * (theta[i - 1] + theta[i]);
        x[i] = x[i - 1] - ds * std::cos(th);   // 꼬리는 −x 쪽
        z[i] = z[i - 1] + ds * std::sin(th);
    }
    float mean = 0;
    for (int i = 0; i <= SPINE_N; i++) mean += z[i];
    mean /= SPINE_N + 1;
    float bob = 0.12f * std::sin(swimPhase * 0.5f);   // 꼬리 박자의 절반으로 위아래로 출렁인다
    for (int i = 0; i <= SPINE_N; i++) spineP[i] = V3(headX + x[i], SHARK_Y + bob, z[i] - mean);
    // 씬 2 화답 — 뛰어오르기(브리칭): 머리부터 포물선을 그리고, 몸은 조금씩 늦게 같은 길을 따라간다
    for (int i = 0; i <= SPINE_N; i++) {
        float tau = (simTime - S2_BREACH - 0.55f * i / SPINE_N) / BREACH_D;
        if (tau > 0 && tau < 1) spineP[i].y += BREACH_H * std::sin(PI * tau);
    }
    for (int i = 0; i <= SPINE_N; i++) {
        int a = max(0, i - 1), b = min(SPINE_N, i + 1);
        spineT[i] = norm(spineP[b] - spineP[a]);
    }
}

// 오프셋 (s, u, v) → 월드 좌표
V3 sharkPoint(V3 off) {
    float f = clamp01(off.x / SHARK_L) * SPINE_N;
    int i = min((int)f, SPINE_N - 1);
    float w = f - i;
    V3 P = lerp(spineP[i], spineP[i + 1], w);
    V3 T = norm(lerp(spineT[i], spineT[i + 1], w));
    V3 side(T.z, 0, -T.x);                        // 수평면에서 접선에 수직
    return P + side * off.y + V3(0, off.z, 0);
}

// ───────────── 소용돌이 집결 ─────────────
// 회오리 축: 부캉이가 형상을 갖추는 자리의 몸 중심 위 수직선
// (씬마다 부캉이가 나타나는 자리가 달라서 변수로 둔다. ringY 는 축 기준 높이)
V3 vortexC(HEAD_X0 - SHARK_L * 0.45f, SHARK_Y, 0);
const float VORTEX_W = 2.2f;   // 회오리 회전 속도(rad/s)

V3 ringPoint(const Drone& d, float t) {
    float a = d.phi0 + VORTEX_W * t;
    return V3(vortexC.x + d.ringR * std::cos(a), vortexC.y + d.ringY, vortexC.z + d.ringR * std::sin(a));
}

// 3차 Hermite: 0 → total 로 가되 시작 각속도 w0 · 끝 각속도 0 (돌던 속도를 이어받아 멈춘다)
float hermiteAngle(float u, float total, float w0dur) {
    float u2 = u * u, u3 = u2 * u;
    return total * (3 * u2 - 2 * u3) + w0dur * (u - 2 * u2 + u3);
}

// 수직축 기준 회전
V3 rotY(V3 v, float a) {
    float c = std::cos(a), s = std::sin(a);
    return V3(c * v.x - s * v.z, v.y, s * v.x + c * v.z);
}

// 사라지는 회오리: 부캉이 몸 중심을 따라다니는 축 둘레를 돌며, 위로 올라가고 넓어진다
V3 vanishRing(const Drone& d, float t, float u) {
    float a = d.phi0 + VORTEX_W * 1.3f * t;
    float r = d.ringR * (0.7f + 0.8f * u);
    float y = SHARK_Y + 0.4f + d.ringY * 0.8f + 2.2f * u * u;
    float cx = headX - SHARK_L * 0.45f;
    return V3(cx + r * std::cos(a), y, r * std::sin(a));
}

// 사라지는 진행도 0 ~ 1 (꼬리부터 차례로)
float vanishU(const Drone& d) { return clamp01((simTime - d.tE) / d.eDur); }

V3 sharkDronePos(Drone& d, V3 target) {
    if (simTime >= d.tE) {
        // ③ 꼬리부터 감겨 올라가며 회오리로 흩어진다: 형상 자리 → 도는 고리로 이징 보간
        float u = vanishU(d);
        return lerp(target, vanishRing(d, simTime, u), smooth(u * 1.6f));
    }
    if (simTime < d.tS) {
        // ① 흩어진 자리 → 도는 회오리 고리 위 자리로 선형 보간
        return lerp(d.start, ringPoint(d, simTime), smooth((simTime - d.t0) / d.dur));
    }
    // ② 나선 하강: (고리 위치 − 목표) 오프셋을 돌리면서 줄여 목표에 닿는다
    if (!d.captured) { d.off0 = ringPoint(d, d.tS) - target; d.captured = true; }
    float u = clamp01((simTime - d.tS) / d.sDur);
    float ang = hermiteAngle(u, 2 * PI, VORTEX_W * d.sDur);   // 한 바퀴 더 돌며 내려앉는다
    float shrink = 1 - smooth(u);
    return target + rotY(d.off0, ang) * shrink;
}

// ───────────── 장면 구성 ─────────────
struct Scene { float t; const char* name; };
const Scene SCENES[] = {
    {0.0f,  "씬 1 — 좁은 수로에서 유영하는 부캉이"},
    {S2_T,  "씬 2 — 부캉이를 보러 온 사람들"},
    {S3_T,  "씬 3 — 헤엄치면서 바다로 나가는 부캉이"},
    {S4_T,  "씬 4 — 바다를 자유롭게 헤엄치는 부캉이"},
};

// ───────────── 관람객 (씬 2) ─────────────
// 수로 난간 위 상공에 사람들의 머리 · 어깨 · 등(뒷모습)을 드론으로 세운다.
// 사람 국소 좌표: x 오른쪽 · y 위 · z 뒤(사람은 −z 쪽 수로를 내려다본다), 원점 = 목 밑
const Col C_CROWD{1.00f, 0.84f, 0.62f};    // 관람객: 따뜻한 흰빛
const Col C_PHONE{0.92f, 0.96f, 1.00f};    // 휴대폰 화면 불빛
const Col C_STICK{0.30f, 0.55f, 1.00f};    // 응원봉 불빛(부캉이 등 색)
const float CROWD_Z = CH_HALF + 1.4f;      // 난간 줄(수로 바깥, 카메라 쪽)
const float CROWD_Y = 0.95f;               // 목 높이(난간 위 상공)

struct Person {
    V3 base;           // 목 밑 월드 위치
    float scale;       // 키 배율(아이는 작게)
    float yaw = 0;     // 고개 돌림(부캉이를 따라봄)
    float phase;       // 숨쉬기 · 들썩임 위상
    float leaveT;      // 하늘로 떠나는 시각(씬 3) — 그때까지 응원한다
    bool phone;        // 응원봉을 드는 사람
    bool across = false;  // 수로 건너편(카메라 반대쪽)에 선 사람 — 국소 좌표를 y 축으로 180° 돌려 세운다
};
std::vector<Person> crowd;

struct LocalPt { V3 p; Part part; float k = 0; };   // k: 팔에서 어깨(0) → 손(1) 위치

std::vector<LocalPt> buildPersonShape(bool phone) {
    std::vector<LocalPt> pts;
    // 머리: 타원체 표면(피보나치 구 표본)
    const int HN = 20;
    for (int i = 0; i < HN; i++) {
        float y = 1 - 2 * (i + 0.5f) / HN, r = std::sqrt(1 - y * y), a = i * 2.39996f;
        pts.push_back({V3(0.20f * r * std::cos(a), 0.36f + 0.23f * y, 0.20f * r * std::sin(a)), P_HEAD});
    }
    pts.push_back({V3(0, 0.07f, 0.02f), P_BODY});   // 목
    for (int side = -1; side <= 1; side += 2)       // 승모근: 목에서 어깨로 비스듬히 내려가는 선
        for (int i = 1; i <= 2; i++) pts.push_back({V3(side * 0.14f * i, 0.07f - 0.035f * i, 0.04f), P_BODY});
    // 어깨 · 등(뒷모습): 높이별로 카메라 쪽(+z)으로 볼록한 등판 호를 따라 점을 놓는다(앞쪽 반은 안 보이므로 생략)
    // 윗몸은 수로 쪽(−z)으로 숙인다
    const float RY[6] = {-0.02f, -0.18f, -0.36f, -0.55f, -0.74f, -0.93f};
    const float RW[6] = {0.44f, 0.42f, 0.37f, 0.32f, 0.28f, 0.26f};   // 어깨가 넓고 허리로 좁아진다
    const int RN[6] = {9, 8, 7, 7, 6, 6};
    for (int k = 0; k < 6; k++)
        for (int i = 0; i < RN[k]; i++) {
            float x = RW[k] * (-1 + 2 * (i + 0.5f * (k % 2 ? 1.0f : 0.5f)) / RN[k]);
            if (std::fabs(x) > RW[k]) continue;
            float bulge = 0.14f * std::sqrt(std::max(0.0f, 1 - (x / RW[k]) * (x / RW[k])));
            float lean = -0.28f * (RY[k] + 0.93f);
            pts.push_back({V3(x, RY[k], lean + bulge), P_BODY});
        }
    // 팔: 어깨에서 난간 위 손까지(난간에 팔을 걸친 자세). 환호하면 어깨를 축으로 번쩍 든다(계층: 사람 → 팔)
    for (int side = -1; side <= 1; side += 2)
        for (int i = 1; i <= 8; i++) pts.push_back({V3((float)side, 0, 0), P_ARM, i / 8.0f});
    if (phone)   // 오른손 응원봉: 손잡이(0) → 끝(1) 막대
        for (int i = 0; i < 7; i++) pts.push_back({V3(1, 0, 0), P_PHONE, i / 6.0f});
    return pts;
}

// 환호 세기: 47초부터 신나고(0.6), 부캉이가 뛰어오르면 최고조(1)
float cheerLevel(const Person& P, float t) {
    float on = smooth((t - S2_CHEER) / 0.8f) * (1 - smooth((t - P.leaveT - 1.5f) / 1.0f));
    float boost = smooth((t - S2_BREACH - 0.5f) / 0.4f) * (1 - smooth((t - S2_BREACH - 3.2f) / 1.0f));
    return on * (0.6f + 0.4f * boost);
}

// 팔 들기(만세): 사람마다 조금씩 늦게
float armUp(const Person& P, float t) {
    return smooth((t - S2_CHEER - 0.06f * P.phase) / 0.5f) * (1 - smooth((t - P.leaveT - 1.5f) / 1.0f));
}

// 팔 위 점(국소): 어깨 S → 손. 내리면 난간 위 손, 들면 머리 위로 뻗어 좌우로 흔든다
V3 armPoint(const Person& P, float side, float k, float t) {
    V3 S(side * 0.46f, -0.04f, -0.02f);
    V3 down(side * 0.30f, -0.55f, -0.55f);
    float wave = 0.16f * std::sin(6.5f * t + P.phase + side);
    V3 up(side * 0.36f + wave, 0.78f, -0.10f);
    V3 H = lerp(down, up, armUp(P, t));
    V3 mid = lerp(S, H, 0.5f) + V3(side * 0.10f, 0, 0) * armUp(P, t);   // 팔꿈치가 바깥으로 살짝
    return k < 0.5f ? lerp(S, mid, k * 2) : lerp(mid, H, k * 2 - 1);
}

// 사람 국소 좌표 → 월드: 머리는 목 기준으로 숙이고(pitch) 고개를 돌린다(yaw), 몸은 고개의 30 %만 돈다
V3 personPoint(const Person& P, V3 p, Part part, float t, float k = 0) {
    if (part == P_ARM) p = armPoint(P, p.x, k, t);
    if (part == P_PHONE) {   // 응원봉: 오른손에 쥐고 팔뚝 방향으로 곧게 뻗어 같이 흔든다
        V3 H = armPoint(P, 1, 1, t);
        V3 dir = norm(H - armPoint(P, 1, 0.6f, t));
        p = H + dir * (0.02f + 0.40f * k);
    }
    // 점프: 통통 뛰어오르고, 착지할 때 살짝 눌린다(스쿼시)
    float c = cheerLevel(P, t);
    float h = std::fabs(std::sin(2 * PI * 0.85f * t + P.phase));
    float jump = c * (0.10f + 0.30f * clamp01((c - 0.6f) / 0.4f)) * h;
    float squash = c * 0.12f * std::pow(1 - h, 4.0f);
    p = V3(p.x * (1 + 0.5f * squash), p.y * (1 - squash), p.z);
    float yawBody = 0.3f * P.yaw;
    if (part == P_HEAD) {
        V3 q = p - V3(0, 0.07f, 0);
        float c = std::cos(0.15f), s = std::sin(0.15f);                  // 수로를 내려다보게 살짝 숙임
        q = V3(q.x, c * q.y + s * q.z, -s * q.y + c * q.z);
        p = rotY(q, -(P.yaw - yawBody)) + V3(0, 0.07f, 0);
    }
    p = rotY(p, -yawBody) * P.scale;
    if (P.across) p = V3(-p.x, p.y, -p.z);   // 건너편: 수로(+z 쪽)를 바라보게 180° 회전
    float breath = 0.015f * std::sin(1.4f * t + P.phase);
    return P.base + p + V3(0, breath + jump * P.scale, 0);
}

void buildCrowd() {
    crowd.clear();
    // 수로 양쪽에 7명씩 14명: 0 ~ 6 카메라 쪽(뒷모습), 7 ~ 13 건너편(앞모습)
    const float XS[14] = {-6.0f, -4.3f, -2.7f, -1.0f, 0.8f, 2.5f, 4.2f,
                          -5.2f, -3.5f, -1.8f, -0.1f, 1.7f, 3.4f, 5.1f};
    const float SC[14] = {1.0f, 0.92f, 1.05f, 0.66f, 0.98f, 1.02f, 0.9f,
                          0.95f, 1.03f, 0.64f, 0.97f, 0.9f, 1.04f, 0.68f};   // 0.7 아래는 아이
    for (int i = 0; i < 14; i++) {
        Person P;
        P.scale = SC[i];
        P.across = i >= 7;
        float z = CROWD_Z + rnd(-0.15f, 0.15f);
        P.base = V3(XS[i] + rnd(-0.2f, 0.2f), CROWD_Y - (1 - SC[i]) * 0.9f, P.across ? -z : z);
        P.phase = rnd(0, 2 * PI);
        P.leaveT = S3_T + 0.3f + 0.35f * (i % 7) + (P.across ? 0.17f : 0);
        P.phone = SC[i] > 0.7f;   // 아이 빼고 모두 응원봉
        crowd.push_back(P);
        for (auto& lp : buildPersonShape(P.phone)) {
            Drone d;
            d.role = R_CROWD;
            d.pid = i;
            d.part = lp.part;
            d.off = lp.p;
            d.ringR = lp.k;   // 팔 위 위치
            d.led = lp.part == P_PHONE ? C_PHONE : C_CROWD;
            // 하늘 위에서 한 사람씩 차례로 내려와 자리를 잡는다
            d.start = P.base + V3(rnd(-1.2f, 1.2f), rnd(3.5f, 5.5f), (P.across ? -1 : 1) * rnd(-0.8f, 1.5f));
            d.pos = d.start;
            d.t0 = S2_APPEAR + (i % 7) * 0.12f + rnd(0, 0.4f);   // 부캉이 회오리와 동시에
            d.dur = S2_CROWD_DUR;
            d.phase = rnd(0, 2 * PI);
            drones.push_back(d);
        }
    }
}

// ───────────── 바닷속 배경 (해초 · 산호 · 물고기 · 물방울) ─────────────
// 모두 드론(빛 점)으로 만든다. 수로(도시 하천)에는 두지 않고 **출구 너머 바다**에만 둔다.
// 씬 3 에서 부캉이가 출구에 다가가면 출구에서 바깥쪽으로 차례로 자라 오르고 켜지며 바다가 펼쳐진다.
const float SEA_X0 = CH_LEN / 2;           // 수로 출구(여기부터 바다)
const float SEA_OPEN = 72.0f;              // 바다가 펼쳐지기 시작하는 시각(씬 3)

// 바다 위치 x 가 펼쳐지는 시각: 출구에서 멀수록 늦게(초당 1.4 씩 바깥으로)
float seaRevealT(float x) { return SEA_OPEN + std::max(0.0f, x - SEA_X0) * 0.7f; }
// 바다 전체가 드러난 정도(배경색 · 물빛 무늬 · 부유물)
float seaOpen(float t) { return smooth((t - (SEA_OPEN + 2.0f)) / 6.0f); }

struct Strand { V3 root; float H, phase; };          // 해초 한 줄기
std::vector<Strand> strands;

struct School { int kind; Col c; float spread; };    // 물고기 떼(kind: 이동 경로 종류)
std::vector<School> schools;

const Col C_WEED_ROOT{0.10f, 0.55f, 0.30f};
const Col C_WEED_TIP{0.55f, 1.00f, 0.55f};
const Col C_BUBBLE{0.75f, 0.90f, 1.00f};

Col mixCol0(Col a, Col b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

void addSeaDrone(Role role, V3 off, V3 start, Col c, int pid, float h, float t0) {
    Drone d;
    d.role = role; d.off = off; d.start = start; d.pos = start; d.led = c;
    d.pid = pid; d.ringR = h;          // ringR 를 매개변수 h(줄기 높이 비율 · 꼬리 여부 등)로 쓴다
    d.t0 = t0; d.dur = 2.5f;
    d.phase = rnd(0, 2 * PI);
    drones.push_back(d);
}

// 가지 산호: 줄기에서 2갈래씩 두 번 갈라진다(가지마다 점 3개)
void coralBranch(std::vector<V3>& pts, V3 p, V3 dir, float l, int depth) {
    for (int i = 1; i <= 3; i++) pts.push_back(p + dir * (l * i / 3));
    if (depth == 0) return;
    V3 q = p + dir * l;
    for (int k = -1; k <= 1; k += 2) {
        float a = k * rnd(0.45f, 0.75f), b = rnd(0, 2 * PI);
        V3 side = norm(V3(std::cos(b), 0, std::sin(b)));
        V3 nd = norm(dir * std::cos(a) + side * std::sin(a));
        coralBranch(pts, q, nd, l * 0.72f, depth - 1);
    }
}

void buildSea() {
    strands.clear(); schools.clear();
    // ① 해초: 수로 바닥 가장자리 · 바깥, 출구 너머 바다까지
    for (int i = 0; i < 170; i++) {
        Strand s;
        float x = rnd(SEA_X0 + 0.3f, SEA_X0 + 37);
        float side = rnd(0, 1) < 0.5f ? -1.0f : 1.0f;
        float z = side * rnd(0.5f, 6.5f);
        bool inside = std::fabs(z) < 1.3f;   // 부캉이가 지나갈 길
        s.root = V3(x, BED_Y, z);
        s.H = inside ? rnd(0.45f, 0.75f) : rnd(1.0f, 2.0f);   // 부캉이 길 위는 낮게(부캉이 아래)
        s.phase = rnd(0, 2 * PI);
        strands.push_back(s);
        int n = 9;
        for (int k = 0; k < n; k++) {
            float h = k / (float)(n - 1);
            addSeaDrone(R_WEED, V3(0, 0, 0), s.root, mixCol0(C_WEED_ROOT, C_WEED_TIP, h), i, h, 0.5f + rnd(0, 2.0f));
        }
    }
    // ② 산호초: 출구 너머 바다(부캉이 길 |z| < 1.3 은 비운다) + 출구 앞 수로 바깥에 몇 개
    const Col CC[4] = {{1.0f, 0.42f, 0.62f}, {1.0f, 0.62f, 0.30f}, {0.78f, 0.46f, 1.0f}, {1.0f, 0.85f, 0.45f}};
    for (int i = 0; i < 40; i++) {
        float x = rnd(SEA_X0 + 0.8f, SEA_X0 + 37);
        float side = rnd(0, 1) < 0.5f ? -1.0f : 1.0f;
        float z = side * rnd(1.4f, 6.5f);
        V3 base(x, BED_Y, z);
        Col c = CC[i % 4];
        std::vector<V3> pts;
        if (i % 3 == 2) {   // 둥근 산호(뇌산호): 반구 표면
            float r = rnd(0.45f, 0.7f);
            for (int k = 0; k < 24; k++) {
                float y = (k + 0.5f) / 24, rr = std::sqrt(1 - y * y), a = k * 2.39996f;
                pts.push_back(base + V3(r * rr * std::cos(a), r * y * 0.8f, r * rr * std::sin(a)));
            }
        } else {            // 가지 산호
            coralBranch(pts, base, norm(V3(rnd(-0.2f, 0.2f), 1, rnd(-0.2f, 0.2f))), rnd(0.5f, 0.75f), 2);
        }
        for (auto& p : pts) addSeaDrone(R_CORAL, p, base, c, i, clamp01((p.y - BED_Y) / 1.2f), 1.0f + rnd(0, 2.5f));
    }
    // ③ 물고기 떼: 0 = 출구 앞 바다에서 맴도는 떼(부캉이가 나오면 흩어진다), 1 · 2 = 산호 위를 도는 떼
    const Col FC[3] = {{1.0f, 0.85f, 0.30f}, {1.0f, 0.55f, 0.22f}, {0.50f, 0.90f, 1.00f}};
    for (int s = 0; s < 3; s++) {
        schools.push_back({s, FC[s], s == 0 ? 0.55f : 0.8f});
        int n = s == 0 ? 14 : 18;
        for (int i = 0; i < n; i++) {
            V3 o(rnd(-1, 1) * schools[s].spread, rnd(-1, 1) * 0.25f, rnd(-1, 1) * schools[s].spread * 0.6f);
            for (int tail = 0; tail <= 1; tail++)   // 물고기 한 마리 = 머리 + 꼬리 드론 2대
                addSeaDrone(R_FISH, o, o, FC[s], s, (float)tail, 2.0f + rnd(0, 1.5f));
            drones.back().phase = drones[drones.size() - 2].phase;   // 머리 · 꼬리 같은 위상
        }
    }
    // ④ 물방울: 바닥에서 떠올라 위로 사라지고 다시 반복
    for (int i = 0; i < 100; i++) {
        V3 root(rnd(SEA_X0 + 0.5f, SEA_X0 + 37), BED_Y, rnd(-5, 5));
        addSeaDrone(R_BUBBLE, root, root, C_BUBBLE, i, rnd(0.3f, 0.6f), rnd(0, 2.0f));
    }
}

// 씬 2 시작: 사라졌던 부캉이 드론을 새 자리에서 다시 회오리로 모이게 한다
void rearmShark(float t0, float x0, float vanishT) {
    headX = x0; swimV = 0;
    vortexC = V3(x0 - SHARK_L * 0.45f, SHARK_Y, 0);
    for (auto& d : drones) {
        if (d.role != R_SHARK) continue;
        d.start = d.pos;                               // 사라진 자리(높은 하늘)에서 출발
        d.t0 = t0 + rnd(0, 1.0f);
        d.dur = 2.0f;
        d.tS = t0 + 3.0f + 1.8f * (d.off.x / SHARK_L) + rnd(0, 0.3f);
        d.sDur = 2.4f;
        d.captured = false;
        d.tE = vanishT + 1.8f * (1 - d.off.x / SHARK_L) + rnd(0, 0.3f);
        d.eDur = 2.8f;
    }
}

// 부캉이가 형상을 갖추고 보이는 정도(경계 드론 · 관람객 반응 세기)
float sharkVisible(float t) {
    return smooth((t - 8.0f) / 2.5f) * (1 - smooth((t - VANISH_T - 0.5f) / 2.5f))
         + smooth((t - (S2_APPEAR + 5.5f)) / 2.5f) * (1 - smooth((t - S2_VANISH - 0.5f) / 2.5f))
         + smooth((t - (S3_APPEAR + 5.5f)) / 2.5f);
}
const int SCENE_COUNT = sizeof(SCENES) / sizeof(SCENES[0]);
const int SCENE_TOTAL = 4;
int curScene = -1;

void resetShow() {
    rng.seed(11);
    simTime = 0;
    curScene = -1;
    drones.clear();

    // 수로 경계 드론: 양옆 일렬. 수로 밖 지상(대기 위치)에서 한쪽 끝부터 차례로 이륙해 제자리로 간다
    int perSide = (int)(CH_LEN / LINE_GAP) + 1;
    for (int side = -1; side <= 1; side += 2)
        for (int i = 0; i < perSide; i++) {
            Drone d;
            d.role = R_LINE;
            float x = -CH_LEN / 2 + i * LINE_GAP;
            d.off = V3(x, LINE_Y, side * (CH_HALF + 0.05f));
            d.start = V3(x, BED_Y + 0.05f, side * (CH_HALF + 2.2f));   // 바닥에서 이륙
            d.pos = d.start;
            d.led = C_LINE;
            d.t0 = 0.5f + i * 0.09f;   // 줄을 따라 차례로
            d.dur = 2.6f;
            d.phase = rnd(0, 2 * PI);
            drones.push_back(d);
        }

    // 부캉이 드론: 높은 공중에 흩어져 있다가 ① 회오리(깔때기)로 모여 돌고
    //            ② 머리부터 꼬리 순서로 나선을 그리며 상어 형상으로 빨려 들어간다
    resetSwim();
    updateSpine();
    int idx = 0;
    for (auto& p : buildSharkShape()) {
        Drone d;
        d.role = R_SHARK;
        d.off = p.off;
        d.led = p.c;
        d.start = V3(rnd(-11, -4), rnd(2.0f, 4.0f), rnd(-1.5f, 1.5f));
        d.pos = d.start;
        d.t0 = 3.0f + rnd(0, 1.0f);      // 회오리로 모이기 시작(6초 전에 고리에 도착)
        d.dur = 2.0f;
        // 회오리 자리: 나선 팔 3개에 나눠 싣고, 높을수록 넓고(깔때기) 더 비틀린다
        float h = rnd(0, 1.0f);
        int arm = idx++ % 3;
        d.phi0 = arm * 2 * PI / 3 + 3.6f * h + rnd(-0.12f, 0.12f);
        d.ringY = 0.9f + 1.5f * h;
        d.ringR = 0.8f + 1.3f * h + rnd(-0.06f, 0.06f);
        d.tS = 6.0f + 1.8f * (p.off.x / SHARK_L) + rnd(0, 0.3f);    // 머리부터 차례로 내려앉는다(10.5초까지)
        d.sDur = 2.4f;
        d.tE = VANISH_T + 1.8f * (1 - p.off.x / SHARK_L) + rnd(0, 0.3f);   // 꼬리부터 감겨 올라간다
        d.eDur = 2.8f;
        d.phase = rnd(0, 2 * PI);
        drones.push_back(d);
    }
    vortexC = V3(HEAD_X0 - SHARK_L * 0.45f, SHARK_Y, 0);

    // 관람객 드론(씬 2부터 내려온다)
    buildCrowd();
    // 바닷속 배경 드론(처음부터 바닥에서 자라 오른다)
    buildSea();
}

// ───────────── 경계 드론 반응 ─────────────
// 부캉이가 지나가면 ① 몸 가까운 드론이 밝아지고 커지며 상어 빛으로 물들고(근접 반응)
//                  ② 꼬리 박자에 맞춰 부캉이 중심에서 앞뒤로 빛 물결이 퍼진다
// 경계 드론 위치는 움직이지 않는다(빛만 반응)
const Col C_REACT{0.70f, 0.88f, 1.00f};   // 부캉이 빛을 받은 색(청백색)
struct LineReact { float prox, wave; };

LineReact lineReaction(float x) {
    // 몸 구간(꼬리 headX − L ~ 머리 headX)까지의 x 거리
    float d = std::max({0.0f, x - headX, (headX - SHARK_L) - x});
    float prox = std::exp(-(d * d) / (0.9f * 0.9f));
    // 물결: 몸 중심에서 거리 r 만큼 늦게 도착하는 사인파, 멀수록 약해진다
    float r = std::fabs(x - (headX - SHARK_L * 0.5f));
    float strength = (0.25f + 0.75f * effort) * std::exp(-r / 4.5f);
    float w = std::sin(swimPhase - 1.4f * r);
    return {prox, strength * std::max(0.0f, w)};
}

// ───────────── 씬 3 빛 안내 ─────────────
// 경계 드론은 움직이지 않고 빛만 바뀐다.
//   ① 달리는 빛: 부캉이 머리 앞에서 출구 쪽으로 빛 펄스가 연달아 달려간다(활주로 유도등처럼)
//   ② 지나온 길: 부캉이 꼬리 뒤쪽 경계는 어둡게 — 앞으로 갈 길만 돋보이게
//   ③ 출구 문: 수로 끝 드론들이 청록색으로 크게 깜빡인다
const Col C_GUIDE{0.45f, 0.95f, 1.00f};   // 안내 빛(청록)
const Col C_GATE{0.35f, 1.00f, 0.70f};    // 출구 문(초록빛)
struct GuideLight { float add, dim, grow, pulse, gate; };

GuideLight guideLight(float x, float t) {
    GuideLight g{0, 0, 0, 0, 0};
    float ahead = x - headX;                       // 머리 앞 거리(+면 앞)
    if (ahead > -0.5f) {
        float front = smooth((ahead + 0.5f) / 1.0f);
        float path = 0.35f * front;                // 앞길 전체를 은은하게 켠다(갈 길)
        // 펄스: 초속 5 로 앞으로 달리고, 3.0 간격으로 이어진다
        float ph = (ahead - 5.0f * t) / 3.0f;
        float c = std::cos(2 * PI * (ph - std::floor(ph)));
        float pulse = std::pow(std::max(0.0f, c), 4.0f) * front;
        g.pulse = std::max(path, pulse);
        g.add = 0.15f * front + 0.55f * pulse;
        g.grow = 0.7f * pulse;
    }
    float behind = (headX - SHARK_L) - x;          // 꼬리 뒤 거리
    g.dim = 0.65f * smooth((behind - 0.5f) / 2.5f);
    if (x > CH_LEN / 2 - 1.3f) {                   // 출구 문(끝 3대씩)
        g.gate = 0.6f + 0.4f * std::sin(2 * PI * 1.2f * t);
        g.add = std::max(g.add, 0.6f * g.gate);
        g.grow = std::max(g.grow, 0.9f * g.gate);
        g.dim = 0;
    }
    return g;
}

Col mixCol(Col a, Col b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

// ───────────── 바닷속 배경 움직임 ─────────────
// 부캉이 몸(머리 ~ 꼬리 구간의 척추선)에서 점 p 까지의 벡터
V3 fromShark(V3 p) {
    V3 best = p - spineP[0];
    for (int i = 4; i <= SPINE_N; i += 4) {
        V3 v = p - spineP[i];
        if (len(v) < len(best)) best = v;
    }
    return best;
}

// 물고기 떼 중심 경로
V3 schoolCenter(int kind, float t) {
    if (kind == 0) return V3(SEA_X0 + 3 + 2.2f * std::cos(0.35f * t), -0.85f + 0.15f * std::sin(0.5f * t), 1.8f * std::sin(0.35f * t));
    if (kind == 1) return V3(SEA_X0 + 5 + 4.0f * std::cos(0.25f * t), -0.75f + 0.2f * std::sin(0.6f * t), 3.0f * std::sin(0.25f * t));
    return V3(SEA_X0 + 9 + 3.0f * std::cos(-0.3f * t + 2), -0.3f + 0.25f * std::sin(0.4f * t), -1 + 3.5f * std::sin(-0.3f * t + 2));
}

void updateSeaDrone(Drone& d) {
    float t = simTime;
    float vis = sharkVisible(t);
    // 나타나기: 씬 3 에서 출구부터 바깥쪽으로 차례로 자라 오르고 켜진다
    float x = d.role == R_WEED ? strands[d.pid].root.x : d.role == R_FISH ? schoolCenter(d.pid, t).x : d.off.x;
    float grow = smooth((t - seaRevealT(x) - (d.t0 - 2.0f) * 0.4f) / d.dur);
    if (d.role == R_WEED) {
        // 해초: 줄기 높이 h 에서 흔들림 = 진폭 · h^1.6 · sin(ωt + 위치 위상) — 뿌리는 고정, 끝으로 갈수록 크게
        const Strand& s = strands[d.pid];
        float h = d.ringR;
        float sway = std::pow(h, 1.6f);
        float a = 1.1f * t + 0.6f * s.root.x + s.phase;
        float bend = 0.18f * h * h * s.H;   // 줄기마다 한쪽으로 살짝 굽은 모양(위상 방향)
        V3 p = s.root + V3((0.26f * std::sin(a) * sway + bend * std::cos(s.phase)) * grow, h * s.H * grow,
                           (0.16f * std::sin(0.8f * a + 1.3f) * sway + bend * std::sin(s.phase)) * grow);
        // 부캉이 물살: 가까이 지나가면 바깥쪽으로 밀리며 파르르 떤다
        V3 v = fromShark(s.root + V3(0, s.H * 0.5f, 0));
        float push = vis * std::exp(-(v.x * v.x + v.z * v.z) / 1.4f) * sway;
        p = p + V3(0.10f * std::sin(7 * t + s.phase), 0, (s.root.z > 0 ? 1 : -1) * 0.30f) * push;
        d.pos = p;
        d.bright = grow * (0.50f + 0.25f * h + 0.15f * push);
        d.size = 0.75f;
    } else if (d.role == R_CORAL) {
        // 산호: 바닥에서 자라 오르고, 은은하게 숨 쉬듯 밝기가 오르내린다
        d.pos = lerp(d.start, d.off, grow);
        d.bright = grow * (0.70f + 0.15f * std::sin(1.3f * t + d.phase));
        d.size = 0.85f;
    } else if (d.role == R_FISH) {
        // 물고기: 떼 중심 경로 + 각자 자리 + 꼬물거림. 부캉이가 다가오면 바깥으로 흩어진다
        int k = d.pid;
        V3 c = schoolCenter(k, t), c0 = schoolCenter(k, t - 0.1f);
        V3 head = norm(c - c0);
        V3 p = c + d.off + V3(0, 0.05f * std::sin(3 * t + d.phase), 0.05f * std::cos(2.6f * t + d.phase));
        V3 v = fromShark(p);
        float dist = len(v);
        if (dist < 1.9f) p = p + norm(v + V3(0, 0.15f, 0)) * ((1.9f - dist) * 1.3f * vis);
        if (d.ringR > 0.5f) {   // 꼬리: 머리 뒤에서 좌우로 꼬리를 친다
            V3 side(head.z, 0, -head.x);
            p = p - head * 0.15f + side * (0.04f * std::sin(9 * t + d.phase));
        }
        d.pos = p;
        d.bright = grow * (d.ringR > 0.5f ? 0.55f : 0.95f);
        d.size = d.ringR > 0.5f ? 0.55f : 0.75f;
    } else {
        // 물방울: 바닥에서 떠올라(속도 ringR) 3.5 높이에서 사라지고 다시 바닥에서 시작
        const float H = 3.5f;
        float y = std::fmod(t * d.ringR + d.phase * H / (2 * PI), H);
        d.pos = d.off + V3(0.06f * std::sin(3 * t + d.phase), y, 0.06f * std::cos(2.5f * t + d.phase));
        d.bright = grow * 0.40f * (1 - y / H) * smooth(y / 0.3f);
        d.size = 0.35f;
    }
}

void updateCrowd(float dt) {
    // 고개 돌림: 부캉이 몸 중심을 향하는 각도를 천천히 따라간다(부캉이가 안 보이면 정면)
    float vis = sharkVisible(simTime);
    float cx = headX - SHARK_L * 0.5f;
    for (auto& P : crowd) {
        float sx = P.across ? -1.0f : 1.0f;   // 건너편 사람은 국소 x 가 월드 −x
        float target = std::atan2(sx * (cx - P.base.x), std::fabs(P.base.z)) * vis;
        target = std::max(-1.0f, std::min(1.0f, target));
        P.yaw += (target - P.yaw) * std::min(1.0f, 1.8f * dt);
    }
}

void updateDrones(float dt) {
    updateSpine();
    updateCrowd(dt);
    // 부캉이가 형상을 갖춘 뒤부터 반응하고, 회오리로 사라지면 반응도 잦아든다
    float sharkOn = sharkVisible(simTime);
    for (auto& d : drones) {
        float u = (simTime - d.t0) / d.dur;
        float e = smooth(u);
        float on = clamp01((simTime - d.t0) / (d.dur * 0.6f));
        if (d.role == R_LINE) {
            // 경계 드론: 줄을 따라 천천히 흐르는 은은한 빛 물결 + 부캉이 반응
            float ready = sharkOn * smooth((simTime - d.t0 - d.dur) / 1.0f);   // 제자리에 선 뒤부터
            LineReact r = lineReaction(d.off.x);
            d.pos = lerp(d.start, d.off, e);   // 선형 보간: 대기 위치 → 제자리(이후 고정)
            float ripple = 0.62f + 0.13f * std::sin(1.2f * simTime - 0.55f * d.off.x);
            d.bright = on * std::min(1.0f, ripple + ready * (0.35f * r.prox + 0.35f * r.wave));
            d.size = 1 + ready * (0.45f * r.prox + 0.25f * r.wave);
            d.led = mixCol(C_LINE, C_REACT, ready * 0.85f * r.prox);
            // 씬 3 빛 안내: 위치는 그대로, 빛만으로 출구까지 길을 연다
            float g = smooth((simTime - S3_GUIDE) / 2.0f);
            if (g > 0) {
                GuideLight gl = guideLight(d.off.x, simTime);
                d.bright = on * std::min(1.0f, d.bright * (1 - g * gl.dim) + g * gl.add);
                d.size += g * gl.grow;
                d.led = mixCol(d.led, gl.gate > 0 ? C_GATE : C_GUIDE, g * std::max(gl.pulse, gl.gate));
            }
            // 씬 4 대형 해산: 출구 쪽부터 차례로 제자리 → 흩어진 목표(위 · 바깥)로 선형 보간한 뒤 꺼지며 퇴장
            float t4 = S4_DISBAND + (CH_LEN / 2 - d.off.x) * 0.15f;
            if (simTime > t4) {
                float u4 = clamp01((simTime - t4) / 4.0f);
                float h1 = std::sin(d.phase * 12.9898f) * 0.5f + 0.5f, h2 = std::sin(d.phase * 78.233f) * 0.5f + 0.5f;
                V3 scatter(d.off.x + (h1 - 0.5f) * 6, 3.0f + 3.5f * h2, d.off.z + (d.off.z > 0 ? 1 : -1) * (3 + 5 * h1));
                d.pos = lerp(d.off, scatter, smooth(u4));
                d.bright *= 1 - smooth((u4 - 0.55f) / 0.45f);
                d.led = mixCol(d.led, C_LINE, smooth(u4 * 2));
            }
        } else if (d.role >= R_WEED) {
            updateSeaDrone(d);   // 바닷속 배경
        } else if (d.role == R_CROWD) {
            // 관람객: 하늘 → 자기 자리로 선형 보간(자리는 고개 돌림 · 숨쉬기로 조금씩 움직인다)
            const Person& P = crowd[d.pid];
            d.pos = lerp(d.start, personPoint(P, d.off, d.part, simTime, d.ringR), e);
            // 씬 3: 한 사람씩 하늘로 떠나며 꺼진다(자리 → 하늘로 선형 보간)
            float leave = smooth((simTime - P.leaveT) / 2.5f);
            if (leave > 0) d.pos = lerp(d.pos, d.pos + V3(0, 4.5f, P.across ? -1.0f : 1.0f), leave);
            if (d.part == P_PHONE) {
                // 휴대폰: 들어 올린 동안 켜진다. 처음엔 사진 찍듯 흰빛으로 번쩍이다가
                // 응원봉처럼 모두 부캉이 색(파랑)으로 바뀌어 같은 박자로 깜빡인다(왼쪽 → 오른쪽으로 살짝 늦게)
                float raise = armUp(P, simTime);
                float flash = std::pow(std::max(0.0f, std::sin(2.3f * simTime + d.phase)), 40.0f);
                float stick = smooth((simTime - S2_STICK) / 0.8f);
                float beat = std::pow(0.5f + 0.5f * std::cos(2 * PI * 1.7f * simTime - 0.5f * P.base.x), 3.0f);
                float burst = std::exp(-std::pow((simTime - (S2_BREACH + BREACH_D * 0.5f)) / 0.25f, 2.0f));   // 뛰어오른 순간 다 같이 찰칵
                d.led = mixCol(mixCol(C_PHONE, C_STICK, stick), C_PHONE, burst);
                d.bright = raise * std::min(1.0f, (1 - stick) * (0.55f + 0.45f * flash) + stick * (0.55f + 0.45f * beat) + burst);
                d.size = 0.6f + raise * ((1 - stick) * 0.8f * flash + stick * (0.25f + 0.45f * beat) + 0.35f * burst);
                d.bright *= 0.75f + 0.25f * d.ringR;   // 손잡이 쪽은 살짝 어둡게
            } else {
                // 머리는 또렷하게, 몸은 허리로 갈수록 흐려져 상반신 실루엣이 된다
                d.bright = on * (d.part == P_HEAD ? 0.50f : 0.38f * (1 - 0.65f * clamp01(-d.off.y / 0.93f)));   // 부캉이가 돋보이게 은은하게
                if (d.part == P_ARM) d.bright = on * (0.40f + 0.35f * armUp(P, simTime));   // 든 팔은 또렷하게
                d.size = 0.7f;
            }
            d.bright *= 1 - leave;
        } else {
            d.pos = sharkDronePos(d, sharkPoint(d.off));   // 회오리 → 나선 하강 → (움직이는) 형상 자리
            // 힘을 낼수록 몸 전체가 밝아진다(돌진 때 가장 밝게)
            d.bright = on * (0.72f + 0.10f * std::sin(3.0f * simTime + d.phase) + 0.25f * effort);
            // 사라질 때: 감겨 올라가는 동안 한 번 밝게 반짝인 뒤 꺼진다
            float v = vanishU(d);
            if (v > 0) d.bright *= (1 + 0.5f * std::sin(PI * clamp01(v * 2))) * (1 - smooth((v - 0.4f) / 0.6f));
        }
    }
}

void sceneCamera(int sc);   // 씬별 카메라(아래 카메라 절)
void updateCamTransition();

void processScenes() {
    int sc = 0;
    for (int i = 0; i < SCENE_COUNT; i++)
        if (simTime >= SCENES[i].t) sc = i;
    if (sc != curScene) {
        if (sc == 1 && curScene == 0) rearmShark(S2_APPEAR, S2_X0, S2_VANISH);
        if (sc == 2 && curScene == 1) rearmShark(S3_APPEAR, S3_X0, 1e8f);   // 씬 3 은 사라지지 않고 씬 4 로 이어진다
        curScene = sc;
        sceneCamera(sc);
        std::printf("[%5.1f초] %s\n", simTime, SCENES[sc].name);
    }
}

void step(float dt) {
    if (simTime >= SHOW_END) return;          // 120초에서 그대로 멈춤
    dt = std::min(dt, SHOW_END - simTime);
    simTime += dt;
    integrateSwim(simTime, dt);
    processScenes();
    updateDrones(dt);
    updateCamTransition();
}

void seek(float t) {
    resetShow();
    while (simTime < std::min(t, SHOW_END)) step(1.0f / 60);
}

// ───────────── 카메라 ─────────────
float camYaw = 0.45f, camPitch = 0.62f, camDist = 8.5f;
V3 camCenter(-5, -0.2f, 0);
int lastX = 0, lastY = 0;
bool dragging = false;
int winW = 1280, winH = 720;

// 씬별 카메라: 씬이 바뀌면 회전 · 기울기 · 거리 · 중심 높이를 2.5초 동안 부드럽게 옮긴다(시점 변환 보간)
struct CamPose { float yaw, pitch, dist, cy, cz; };
const CamPose SCENE_CAM[] = {
    {0.45f, 0.62f, 8.5f, -0.2f, 0.0f},   // 씬 1: 비스듬히 내려다보기
    {0.20f, 0.62f, 11.0f, 0.0f, 0.4f},    // 씬 2: 관람객 어깨 너머로 수로를 내려다보기
    {-0.80f, 0.55f, 8.5f, -0.2f, 0.0f},  // 씬 3: 부캉이 비스듬히 뒤에서 출구 쪽을 바라보는 추적 시점
    {-0.80f, 0.55f, 8.5f, -0.2f, 0.0f},  // 씬 4: 씬 3 과 같은 시점으로 계속 따라간다
};
CamPose camFrom, camTo;
float camT0 = -100;
bool camLocked = false;   // --cam 으로 시점을 지정하면 씬 카메라를 쓰지 않는다

void sceneCamera(int sc) {
    if (camLocked) return;
    camFrom = {camYaw, camPitch, camDist, camCenter.y, camCenter.z};
    camTo = SCENE_CAM[std::min(sc, (int)(sizeof(SCENE_CAM) / sizeof(SCENE_CAM[0])) - 1)];
    camT0 = simTime;
    if (sc == 0) { camFrom = camTo; }   // 처음 · 되감기는 바로 그 자리에서
}

void updateCamTransition() {
    float u = (simTime - camT0) / 2.5f;
    if (camLocked || u < 0 || u > 1.0001f) return;
    float e = smooth(u);
    camYaw = camFrom.yaw + (camTo.yaw - camFrom.yaw) * e;
    camPitch = camFrom.pitch + (camTo.pitch - camFrom.pitch) * e;
    camDist = camFrom.dist + (camTo.dist - camFrom.dist) * e;
    camCenter.y = camFrom.cy + (camTo.cy - camFrom.cy) * e;
    camCenter.z = camFrom.cz + (camTo.cz - camFrom.cz) * e;
}

// ───────────── 퐁 반사 셰이더 ─────────────
const char* VS = R"(
#version 120
varying vec3 vP;   // 눈 좌표계 위치
varying vec3 vN;   // 눈 좌표계 법선
varying vec4 vC;
varying vec3 vW;   // 월드 위치(바닥 물빛 무늬용)
void main() {
    vW = gl_Vertex.xyz;
    vP = (gl_ModelViewMatrix * gl_Vertex).xyz;
    vN = gl_NormalMatrix * gl_Normal;   // 비균일 크기 변환에도 맞는 법선 변환(역전치)
    vC = gl_Color;
    gl_Position = ftransform();
}
)";

const char* FS = R"(
#version 120
varying vec3 vP;
varying vec3 vN;
varying vec4 vC;
uniform vec3 uL0, uL0c;   // 광원 0: 달빛(방향광) — 눈 좌표계 방향 · 색
uniform vec3 uL1, uL1c;   // 광원 1: 도시 불빛(방향광)
uniform vec3 uAmb;        // 주변광
uniform float uKs;        // 정반사 계수
uniform float uShin;      // 광택 지수
uniform float uEmit;      // 자체 발광(LED)
uniform float uTime;      // 시간(물빛 무늬가 일렁이게)
uniform float uCaustic;   // 물빛 무늬 세기
varying vec3 vW;
// 바닥 물빛 무늬(코스틱): 방향이 다른 사인파 세 개를 겹쳐 밝은 그물 무늬를 만든다
float caustic(vec2 p, float t) {
    float a = sin(p.x * 2.1 + t * 0.9) + sin(p.y * 2.6 - t * 1.2) + sin((p.x + p.y) * 1.7 + t * 0.7);
    float b = sin(p.x * 1.3 - p.y * 2.2 - t * 1.1) + sin(p.y * 1.1 + t * 0.5);
    return pow(clamp(1.0 - abs(a * 0.33 + b * 0.25), 0.0, 1.0), 12.0);
}
vec3 phong(vec3 N, vec3 V, vec3 L, vec3 lc, vec3 c) {
    float diff = max(dot(N, L), 0.0);
    vec3 R = reflect(-L, N);
    float spec = diff > 0.0 ? pow(max(dot(R, V), 0.0), uShin) : 0.0;
    return lc * (diff * c + uKs * spec);
}
void main() {
    vec3 N = normalize(vN);
    if (!gl_FrontFacing) N = -N;
    vec3 V = normalize(-vP);
    vec3 c = vC.rgb;
    vec3 col = uAmb * c
             + phong(N, V, normalize(uL0), uL0c, c)
             + phong(N, V, normalize(uL1), uL1c, c);
    col = mix(col, c, uEmit);
    col += uCaustic * smoothstep(12.0, 15.0, vW.x) * vec3(0.22, 0.48, 0.58) * caustic(vW.xz, uTime);   // 출구 너머 바다에만
    gl_FragColor = vec4(col, vC.a);
}
)";

GLuint prog;
GLint uL0, uL0c, uL1, uL1c, uAmb, uKs, uShin, uEmit, uTime, uCaustic;

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::printf("셰이더 컴파일 실패:\n%s\n", log);
        std::exit(1);
    }
    return s;
}

void initShader() {
    prog = glCreateProgram();
    glAttachShader(prog, compile(GL_VERTEX_SHADER, VS));
    glAttachShader(prog, compile(GL_FRAGMENT_SHADER, FS));
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(prog, sizeof log, nullptr, log);
        std::printf("셰이더 링크 실패:\n%s\n", log);
        std::exit(1);
    }
    uL0 = glGetUniformLocation(prog, "uL0");   uL0c = glGetUniformLocation(prog, "uL0c");
    uL1 = glGetUniformLocation(prog, "uL1");   uL1c = glGetUniformLocation(prog, "uL1c");
    uAmb = glGetUniformLocation(prog, "uAmb"); uKs = glGetUniformLocation(prog, "uKs");
    uShin = glGetUniformLocation(prog, "uShin"); uEmit = glGetUniformLocation(prog, "uEmit");
    uTime = glGetUniformLocation(prog, "uTime"); uCaustic = glGetUniformLocation(prog, "uCaustic");
}

void material(float ks, float shin, float emit) {
    glUniform1f(uKs, ks); glUniform1f(uShin, shin); glUniform1f(uEmit, emit);
}

// 월드 방향 → 눈 좌표계 방향 (현재 모델뷰 행렬의 회전 부분)
V3 toEye(const float* m, V3 d) {
    return V3(m[0] * d.x + m[4] * d.y + m[8] * d.z,
              m[1] * d.x + m[5] * d.y + m[9] * d.z,
              m[2] * d.x + m[6] * d.y + m[10] * d.z);
}

// LED 빛 번짐: 원형 그라데이션 텍스처를 붙인 빌보드(항상 카메라를 향하는 사각형)를 가산 블렌딩
GLuint glowTex;
V3 camRight(1, 0, 0), camUp(0, 1, 0), camEye;

void buildGlowTexture() {
    const int S = 64;
    std::vector<unsigned char> px(S * S * 4);
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            float dx = (x + 0.5f) / S * 2 - 1, dy = (y + 0.5f) / S * 2 - 1;
            float r2 = dx * dx + dy * dy;
            float a = r2 >= 1 ? 0 : std::exp(-4.5f * r2) * (1 - r2);   // 가우시안 감쇠
            unsigned char* p = &px[(y * S + x) * 4];
            p[0] = p[1] = p[2] = 255;
            p[3] = (unsigned char)(a * 255);
        }
    glGenTextures(1, &glowTex);
    glBindTexture(GL_TEXTURE_2D, glowTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, S, S, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
}

// 드론 한 대 = 광원 하나 (큰 번짐 + 밝은 중심)
void drawGlow() {
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, glowTex);
    const float sizes[2] = {0.30f, 0.09f};   // 큰 번짐 · 작은 밝은 중심 (월드 단위 반지름)
    const float gains[2] = {0.45f, 1.0f};
    glBegin(GL_QUADS);
    for (int pass = 0; pass < 2; pass++) {
        for (auto& d : drones) {
            V3 R = camRight * (sizes[pass] * d.size), U = camUp * (sizes[pass] * d.size);
            // 카메라 바로 앞 드론은 번짐이 화면을 덮지 않도록 줄인다
            float nearFade = clamp01((len(d.pos - camEye) - 0.4f) / 1.4f);
            float b = d.bright * gains[pass] * nearFade;
            if (b < 0.004f) continue;
            glColor4f(d.led.r, d.led.g, d.led.b, b);
            V3 c = d.pos - V3(0, 0.014f, 0);
            V3 q0 = c - R - U, q1 = c + R - U, q2 = c + R + U, q3 = c - R + U;
            glTexCoord2f(0, 0); glVertex3f(q0.x, q0.y, q0.z);
            glTexCoord2f(1, 0); glVertex3f(q1.x, q1.y, q1.z);
            glTexCoord2f(1, 1); glVertex3f(q2.x, q2.y, q2.z);
            glTexCoord2f(0, 1); glVertex3f(q3.x, q3.y, q3.z);
        }
    }
    glEnd();
    glDisable(GL_TEXTURE_2D);
}

// ───────────── 바닥 ─────────────
// 수로 바닥 높이(BED_Y)에 넓은 바닥을 깐다
void drawFloor() {
    const float X = 60, Z = 40;   // 씬 4 넓은 바다에서도 끝이 보이지 않게
    material(0.15f, 16, 0);
    glUniform1f(uTime, simTime);
    float so = seaOpen(simTime);
    glUniform1f(uCaustic, 0.16f * so);   // 물빛 무늬: 바다가 펼쳐지면서 켜진다(셰이더에서 바다 구간만)
    // 수로 구간은 어두운 회색, 출구 너머는 바다가 펼쳐지면 푸른 모래색으로(꼭짓점 색 보간)
    const float CAN[3] = {0.06f, 0.08f, 0.11f}, SEA[3] = {0.05f, 0.10f, 0.14f};
    float sea[3];
    for (int i = 0; i < 3; i++) sea[i] = CAN[i] + (SEA[i] - CAN[i]) * so;
    const float xs[4] = {-X, SEA_X0 - 0.5f, SEA_X0 + 2.5f, X};
    glNormal3f(0, 1, 0);
    glBegin(GL_QUADS);
    for (int k = 0; k < 3; k++) {
        const float* c0 = k == 0 ? CAN : (k == 1 ? CAN : sea);
        const float* c1 = k == 0 ? CAN : sea;
        glColor3fv(c0); glVertex3f(xs[k], BED_Y, Z);
        glColor3fv(c1); glVertex3f(xs[k + 1], BED_Y, Z);
        glColor3fv(c1); glVertex3f(xs[k + 1], BED_Y, -Z);
        glColor3fv(c0); glVertex3f(xs[k], BED_Y, -Z);
    }
    glEnd();
}

// ───────────── 렌더링 ─────────────
std::vector<V3> bgStars, seaSnow;   // 밤하늘 별 · 바다 부유물

// 한글 글자: Windows 글꼴(맑은 고딕)의 글자를 처음 쓸 때 디스플레이 리스트로 만들어 두고 다시 쓴다
HFONT hudFont = nullptr;
std::map<wchar_t, GLuint> glyphList;
bool showHelp = true;

HDC hudDC() {
    HDC dc = wglGetCurrentDC();
    if (!hudFont)
        hudFont = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, HANGUL_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Malgun Gothic");
    SelectObject(dc, hudFont);
    return dc;
}

int textWidthW(const wchar_t* s) {
    SIZE sz{};
    GetTextExtentPoint32W(hudDC(), s, (int)wcslen(s), &sz);
    return sz.cx;
}

void drawTextW(const wchar_t* s, int x, int y) {
    HDC dc = hudDC();
    glRasterPos2i(x, y);
    for (; *s; s++) {
        auto it = glyphList.find(*s);
        if (it == glyphList.end()) {
            GLuint l = glGenLists(1);
            wglUseFontBitmapsW(dc, *s, 1, l);
            it = glyphList.emplace(*s, l).first;
        }
        glCallList(it->second);
    }
}

// 우측 상단 조작 설명(H 로 숨기기 · 보이기)
void drawHelp() {
    static const wchar_t* L[] = {
        L"Space  일시정지 / 재생",
        L"1 ~ 4  씬 이동",
        L"R  처음부터",
        L"+ / −  재생 속도",
        L"[ / ]  꼬리 진폭",
        L"F  부캉이 따라가기",
        L"드래그 · 방향키  시점 회전",
        L"휠  확대 · 축소",
        L"H  설명 숨기기   Esc  종료",
    };
    const int N = sizeof(L) / sizeof(L[0]), LH = 21, PAD = 10;
    int w = 0;
    for (int i = 0; i < N; i++) w = max(w, textWidthW(L[i]));
    w = w * 11 / 10 + 6;   // 글꼴 비트맵 간격이 잰 폭보다 조금 넓다
    int x0 = winW - w - 2 * PAD - 14, y1 = winH - 12, y0 = y1 - N * LH - PAD;
    glColor4f(0.02f, 0.03f, 0.06f, 0.55f);   // 반투명 바탕
    glBegin(GL_QUADS);
    glVertex2i(x0, y0); glVertex2i(winW - 14, y0); glVertex2i(winW - 14, y1); glVertex2i(x0, y1);
    glEnd();
    glColor4f(0.85f, 0.9f, 1.0f, 0.95f);
    for (int i = 0; i < N; i++) drawTextW(L[i], x0 + PAD, y1 - PAD - 12 - i * LH);
}

void drawHud() {
    glUseProgram(0);
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
    gluOrtho2D(0, winW, 0, winH);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.8f, 0.85f, 0.95f, 0.9f);
    char buf[128];
    std::snprintf(buf, sizeof buf, "%d/%d   %.1fs   x%.2g   A=%.2f (%.2f)   e=%.2f   v=%.2f   x=%.1f%s%s", curScene + 1, SCENE_TOTAL,
                  simTime, speed, curA, waveA, effort, swimV, headX,
                  follow ? "   [F]" : "", paused ? "   ||" : "");
    glRasterPos2i(14, winH - 24);
    glutBitmapString(GLUT_BITMAP_HELVETICA_18, (const unsigned char*)buf);
    if (showHelp) drawHelp();
    glPopMatrix();
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

void render() {
    // 배경색: 밤 수로 → (씬 3 에서 바다가 펼쳐지면) 깊은 바닷물 색
    float so = seaOpen(simTime);
    glClearColor(0.008f - 0.004f * so, 0.012f + 0.010f * so, 0.03f + 0.015f * so, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // 시점 변환: 궤도 카메라(따라가기 켜면 부캉이를 따라 중심 이동)
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(45, (double)winW / winH, 0.1, 300);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    V3 eye = camCenter + V3(std::cos(camPitch) * std::sin(camYaw), std::sin(camPitch), std::cos(camPitch) * std::cos(camYaw)) * camDist;
    gluLookAt(eye.x, eye.y, eye.z, camCenter.x, camCenter.y, camCenter.z, 0, 1, 0);
    camEye = eye;
    float mv[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, mv);
    camRight = V3(mv[0], mv[4], mv[8]);   // 시점 행렬의 1·2행 = 월드에서 본 카메라 오른쪽 · 위쪽
    camUp = V3(mv[1], mv[5], mv[9]);

    // 배경 별 (셰이더 없이)
    glUseProgram(0);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glEnable(GL_POINT_SMOOTH);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glPointSize(1.5f);
    glColor4f(0.7f, 0.75f, 1.0f, 0.35f * (1 - so));   // 밤하늘 별(바다가 펼쳐지면 사라진다)
    glBegin(GL_POINTS);
    for (auto& s : bgStars) glVertex3f(s.x, s.y, s.z);
    glEnd();
    glColor4f(0.6f, 0.8f, 0.9f, 0.30f * so);         // 바다 부유물(마린 스노): 천천히 가라앉는 작은 입자
    glBegin(GL_POINTS);
    for (auto& s : seaSnow) {
        float y = BED_Y + std::fmod(s.y - BED_Y - 0.08f * simTime + 800.0f, 6.0f);
        glVertex3f(s.x + 0.2f * std::sin(0.3f * simTime + s.z), y, s.z);
    }
    glEnd();

    // ① 바닥: 깊이 쓰기 켜고 퐁 셰이더로
    glUseProgram(prog);
    V3 l0 = toEye(mv, norm(V3(-0.4f, 1.0f, 0.5f)));
    V3 l1 = toEye(mv, norm(V3(0.8f, 0.35f, -0.6f)));
    glUniform3f(uL0, l0.x, l0.y, l0.z); glUniform3f(uL0c, 0.62f, 0.68f, 0.85f);
    glUniform3f(uL1, l1.x, l1.y, l1.z); glUniform3f(uL1c, 0.35f, 0.25f, 0.18f);
    glUniform3f(uAmb, 0.16f, 0.17f, 0.22f);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    drawFloor();

    // ② 드론(광원): 가산 블렌딩 — 빛이 겹칠수록 밝아진다. 깊이 쓰기는 끈다
    glUseProgram(0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    drawGlow();
    glDepthMask(GL_TRUE);

    drawHud();
}

// ───────────── 확인용 화면 저장(--shot 시각…) ─────────────
std::vector<float> shotTimes;

void saveBmp(const char* path) {
    int w = winW, h = winH, row = (w * 3 + 3) & ~3;
    std::vector<unsigned char> px(row * h);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_BGR_EXT, GL_UNSIGNED_BYTE, px.data());
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + (DWORD)px.size();
    ih.biSize = sizeof ih; ih.biWidth = w; ih.biHeight = h;
    ih.biPlanes = 1; ih.biBitCount = 24; ih.biSizeImage = (DWORD)px.size();
    if (FILE* f = std::fopen(path, "wb")) {
        std::fwrite(&fh, sizeof fh, 1, f);
        std::fwrite(&ih, sizeof ih, 1, f);
        std::fwrite(px.data(), 1, px.size(), f);
        std::fclose(f);
    }
}

void followCamera(float a) {
    if (follow) camCenter.x += (headX - 1.6f - camCenter.x) * a;
}

void takeShots() {
    showHelp = false;   // 저장 화면에는 조작 설명을 넣지 않는다
    for (float t : shotTimes) {
        seek(t);
        followCamera(1.0f);
        render();
        char name[64];
        std::snprintf(name, sizeof name, "shot_%05.1f.bmp", t);
        saveBmp(name);
        std::printf("저장: %s\n", name);
    }
    std::exit(0);
}

void display() {
    if (!shotTimes.empty()) takeShots();
    render();
    glutSwapBuffers();
}

void reshape(int w, int h) {
    winW = w; winH = h > 0 ? h : 1;
    glViewport(0, 0, winW, winH);
}

void tick(int) {
    if (!paused) step(speed / 60.0f);
    followCamera(0.05f);
    glutPostRedisplay();
    glutTimerFunc(16, tick, 0);
}

// ───────────── 입력 ─────────────
void keyboard(unsigned char k, int, int) {
    switch (k) {
    case 27: std::exit(0);
    case ' ': paused = !paused; break;
    case 'r': case 'R': resetShow(); break;
    case 'f': case 'F': follow = !follow; break;
    case 'h': case 'H': showHelp = !showHelp; break;
    case '+': case '=': speed = min(speed * 2, 8.0f); break;
    case '-': case '_': speed = max(speed / 2, 0.25f); break;
    case '[': waveA = max(waveA - 0.05f, 0.0f); break;   // 진폭 줄이기(비교 시연용)
    case ']': waveA = min(waveA + 0.05f, 0.8f); break;   // 진폭 키우기
    default:
        if (k >= '1' && k <= '9' && k - '1' < SCENE_COUNT) seek(SCENES[k - '1'].t);
    }
}

void special(int k, int, int) {
    if (k == GLUT_KEY_LEFT) camYaw -= 0.08f;
    if (k == GLUT_KEY_RIGHT) camYaw += 0.08f;
    if (k == GLUT_KEY_UP) camPitch = min(camPitch + 0.05f, 1.45f);
    if (k == GLUT_KEY_DOWN) camPitch = max(camPitch - 0.05f, -0.3f);
}

void mouse(int button, int state, int x, int y) {
    if (button == GLUT_LEFT_BUTTON) { dragging = state == GLUT_DOWN; lastX = x; lastY = y; }
    if (state == GLUT_DOWN && button == 3) camDist = max(camDist * 0.9f, 2.0f);
    if (state == GLUT_DOWN && button == 4) camDist = min(camDist * 1.1f, 60.0f);
}

void motion(int x, int y) {
    if (!dragging) return;
    camYaw -= (x - lastX) * 0.008f;
    camPitch = max(-0.3f, min(1.45f, camPitch + (y - lastY) * 0.006f));
    lastX = x; lastY = y;
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    glutInit(&argc, argv);
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--shot")
            while (i + 1 < argc && argv[i + 1][0] != '-') shotTimes.push_back((float)std::atof(argv[++i]));
        else if (a == "--cam" && i + 3 < argc) {
            camYaw = (float)std::atof(argv[++i]); camPitch = (float)std::atof(argv[++i]); camDist = (float)std::atof(argv[++i]);
            camLocked = true;
        }
    }
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGBA | GLUT_DEPTH | GLUT_MULTISAMPLE);
    glutInitWindowSize(winW, winH);
    glutCreateWindow("bukangi");
    if (HWND h = FindWindowA(nullptr, "bukangi")) SetWindowTextW(h, L"부캉이의 바다 귀환");

    loadGL();
    initShader();
    buildGlowTexture();
    glEnable(GL_MULTISAMPLE);

    std::mt19937 starRng(3);
    std::uniform_real_distribution<float> U(-1, 1);
    for (int i = 0; i < 700; i++) {
        V3 p(U(starRng), std::fabs(U(starRng)) * 0.8f + 0.05f, U(starRng));
        bgStars.push_back(p * (100.0f / len(p)));
        // 바다 부유물: 출구 너머 바다 상자 안(렌더링 때 천천히 가라앉고 바닥에서 다시 시작)
        seaSnow.push_back(V3(SEA_X0 + 19 + U(starRng) * 21, BED_Y + (U(starRng) + 1) * 3, U(starRng) * 9));
    }

    resetShow();
    int nLine = 0, nShark = 0, nCrowd = 0, nSea = 0;
    for (auto& d : drones) (d.role == R_LINE ? nLine : d.role == R_SHARK ? nShark : d.role == R_CROWD ? nCrowd : nSea)++;
    std::printf("부캉이의 바다 귀환 (수로 경계 %d대 · 부캉이 %d대 · 관람객 %d대 · 바닷속 %d대)\n", nLine, nShark, nCrowd, nSea);
    std::printf("조작: 마우스 끌기·방향키 = 카메라 회전 | 휠 = 확대·축소 | 스페이스 = 일시정지 | F = 따라가기\n");
    std::printf("      +/- = 재생 속도 | [ ] = 유영 진폭 | 1~%d = 씬 이동 | R = 처음부터 | ESC = 종료\n\n", SCENE_COUNT);

    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutKeyboardFunc(keyboard);
    glutSpecialFunc(special);
    glutMouseFunc(mouse);
    glutMotionFunc(motion);
    glutTimerFunc(16, tick, 0);
    glutMainLoop();
    return 0;
}
