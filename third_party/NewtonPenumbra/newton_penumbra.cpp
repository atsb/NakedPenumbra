/*
 * NewtonPenumbra - Native 64-bit implementation of the Newton 1.53 physics API.
 */
#include <cstddef>
#include "Newton.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <numeric>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

// set NEWTONPENUMBRA_TRACE=1 for per-stage timings
// or NEWTONPENUMBRA_TRACE_PAIRS=1 for detailed pair diagnostics.
static bool environmentFlagEnabled(const char* name) {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0 || !value)
        return false;
    const bool enabled = value[0] == '1';
    std::free(value);
    return enabled;
#else
    const char* value = std::getenv(name);
    return value && value[0] == '1';
#endif
}

static bool traceEnabled() {
    static const bool enabled = environmentFlagEnabled("NEWTONPENUMBRA_TRACE");
    return enabled;
}

static bool tracePairEnabled() {
    static const bool enabled = environmentFlagEnabled("NEWTONPENUMBRA_TRACE_PAIRS");
    return enabled;
}

static FILE* traceFileHandle() {
    static FILE* file = []() -> FILE* {
#if defined(_MSC_VER)
        FILE* output = nullptr;
        if (fopen_s(&output, "NewtonPenumbra.trace.log", "wb") != 0)
            return nullptr;
        return output;
#else
        return std::fopen("NewtonPenumbra.trace.log", "wb");
#endif
    }();
    return file;
}

static void traceWriteV(const char* format, va_list args) {
    char buffer[2048];
    const int count = std::vsnprintf(buffer, sizeof(buffer), format, args);
    if (count <= 0)
        return;
    FILE* file = traceFileHandle();
    if (!file)
        return;
    const std::size_t bytes = static_cast<std::size_t>(count) < sizeof(buffer)
                                  ? static_cast<std::size_t>(count)
                                  : sizeof(buffer) - 1;
    (void)std::fwrite(buffer, 1, bytes, file);
    (void)std::fflush(file);

    // Also append physics trace lines to PenumbraStartup.trace.log so startup
    // and physics timings appear in a single chronological log.
    FILE* startupFile = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&startupFile, "PenumbraStartup.trace.log", "ab") != 0)
        startupFile = nullptr;
#else
    startupFile = std::fopen("PenumbraStartup.trace.log", "ab");
#endif
    if (startupFile) {
        static const char prefix[] = "[NewtonPenumbra] ";
        (void)std::fwrite(prefix, 1, sizeof(prefix) - 1, startupFile);
        (void)std::fwrite(buffer, 1, bytes, startupFile);
        (void)std::fflush(startupFile);
        std::fclose(startupFile);
    }
}

static void traceStartupLog(std::uint64_t updateId, const char* format, ...) {
    (void)updateId;
    if (!traceEnabled())
        return;
    va_list args;
    va_start(args, format);
    traceWriteV(format, args);
    va_end(args);
}

static void traceStartupEventLog(std::uint64_t eventId, const char* format, ...) {
    (void)eventId;
    if (!traceEnabled())
        return;
    va_list args;
    va_start(args, format);
    traceWriteV(format, args);
    va_end(args);
}

static void tracePairLog(const char* format, ...) {
    if (!traceEnabled() && !tracePairEnabled())
        return;
    va_list args;
    va_start(args, format);
    traceWriteV(format, args);
    va_end(args);
}

constexpr dFloat kEpsilon = static_cast<dFloat>(1.0e-6);
constexpr dFloat kPi = static_cast<dFloat>(3.14159265358979323846);

struct Vec3 {
    dFloat x = 0, y = 0, z = 0;
    Vec3() = default;
    Vec3(dFloat ax, dFloat ay, dFloat az) : x(ax), y(ay), z(az) {
    }
    Vec3 operator+(const Vec3& b) const {
        return {x + b.x, y + b.y, z + b.z};
    }
    Vec3 operator-(const Vec3& b) const {
        return {x - b.x, y - b.y, z - b.z};
    }
    Vec3 operator*(dFloat s) const {
        return {x * s, y * s, z * s};
    }
    Vec3 operator/(dFloat s) const {
        return std::abs(s) > kEpsilon ? Vec3{x / s, y / s, z / s} : Vec3{};
    }
    Vec3& operator+=(const Vec3& b) {
        x += b.x;
        y += b.y;
        z += b.z;
        return *this;
    }
    Vec3& operator-=(const Vec3& b) {
        x -= b.x;
        y -= b.y;
        z -= b.z;
        return *this;
    }
};

static Vec3 load3(const dFloat* p) {
    return p ? Vec3{p[0], p[1], p[2]} : Vec3{};
}

static void store3(dFloat* p, const Vec3& v) {
    if (p) {
        p[0] = v.x;
        p[1] = v.y;
        p[2] = v.z;
    }
}

static dFloat dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

static dFloat length2(const Vec3& v) {
    return dot(v, v);
}

static dFloat length(const Vec3& v) {
    return std::sqrt(std::max<dFloat>(0, length2(v)));
}

static Vec3 normalized(const Vec3& v, const Vec3& fallback = Vec3{0, 1, 0}) {
    const dFloat n = length(v);
    return n > kEpsilon ? v / n : fallback;
}

static Vec3 clampVec(const Vec3& p, const Vec3& lo, const Vec3& hi) {
    return {std::max(lo.x, std::min(hi.x, p.x)), std::max(lo.y, std::min(hi.y, p.y)),
            std::max(lo.z, std::min(hi.z, p.z))};
}

struct Matrix {
    // Newton 1.53 matrix layout
    std::array<dFloat, 16> m{};
    Matrix() {
        identity();
    }
    explicit Matrix(const dFloat* src) {
        if (src)
            std::copy(src, src + 16, m.begin());
        else
            identity();
    }
    void identity() {
        m.fill(0);
        m[0] = m[5] = m[10] = m[15] = 1;
    }
};
static Vec3 transformDirection(const Matrix& m, const Vec3& p) {
    return {m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z, m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z,
            m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z};
}

static Vec3 transformPoint(const Matrix& m, const Vec3& p) {
    return transformDirection(m, p) + Vec3{m.m[12], m.m[13], m.m[14]};
}

static Vec3 inverseTransformPoint(const Matrix& m, const Vec3& p) {
    const Vec3 q = p - Vec3{m.m[12], m.m[13], m.m[14]};
    return {dot(q, Vec3{m.m[0], m.m[1], m.m[2]}), dot(q, Vec3{m.m[4], m.m[5], m.m[6]}),
            dot(q, Vec3{m.m[8], m.m[9], m.m[10]})};
}

static Matrix multiply(const Matrix& a, const Matrix& b) {
    Matrix r;
    for (int col = 0; col < 3; ++col) {
        const Vec3 axis =
            transformDirection(a, Vec3{b.m[col * 4], b.m[col * 4 + 1], b.m[col * 4 + 2]});
        r.m[col * 4] = axis.x;
        r.m[col * 4 + 1] = axis.y;
        r.m[col * 4 + 2] = axis.z;
        r.m[col * 4 + 3] = 0;
    }
    const Vec3 t = transformPoint(a, Vec3{b.m[12], b.m[13], b.m[14]});
    r.m[12] = t.x;
    r.m[13] = t.y;
    r.m[14] = t.z;
    r.m[15] = 1;
    return r;
}

static void rotateMatrix(Matrix& m, const Vec3& angularVelocity, dFloat dt) {
    const dFloat speed = length(angularVelocity);
    if (speed < kEpsilon || dt <= 0)
        return;
    const Vec3 axis = angularVelocity / speed;
    const dFloat angle = speed * dt;
    const dFloat c = std::cos(angle), s = std::sin(angle);
    const auto rotate = [&](const Vec3& v) {
        return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1 - c));
    };
    for (int col = 0; col < 3; ++col) {
        const Vec3 rotated = rotate(Vec3{m.m[col * 4], m.m[col * 4 + 1], m.m[col * 4 + 2]});
        m.m[col * 4] = rotated.x;
        m.m[col * 4 + 1] = rotated.y;
        m.m[col * 4 + 2] = rotated.z;
    }
}

struct WorldImpl;
struct BodyImpl;
struct CollisionImpl;
struct JointImpl;

struct Triangle {
    Vec3 a, b, c;
    int attribute = 0;
};
struct TreeBvhNode {
    Vec3 minimum{}, maximum{};
    std::size_t first = 0, count = 0;
    int left = -1, right = -1;
};
enum class ShapeType { Null, Sphere, Box, Capsule, Cylinder, Compound, Tree };

struct CollisionImpl {
    WorldImpl* world = nullptr;
    ShapeType type = ShapeType::Null;
    int references = 1;
    Vec3 size{};  // box full extents; sphere radii; capsule/cylinder radius,height,unused
    Matrix offset{};
    std::vector<Triangle> triangles;
    // Local-space BVH accelerating triangle queries on static level meshes.
    std::vector<std::size_t> treeTriangleOrder;
    std::vector<TreeBvhNode> treeBvhNodes;
    Vec3 treeBoundsMin{}, treeBoundsMax{};
    bool treeBoundsValid = false;
    std::vector<CollisionImpl*> children;
    unsigned userId = 0;
    NewtonTreeCollisionCallback treeCallback = nullptr;
    bool building = false;
    bool treeOptimized = false;
    std::uint64_t treeBuildId = 0;
};

struct ContactImpl {
    Vec3 point{};
    // Local contact anchors let positional projection re-measure remaining
    // penetration after earlier corrections without rerunning narrowphase.
    Vec3 localPointA{}, localPointB{};
    Vec3 normal{0, 1, 0};  // normal from body A toward body B
    dFloat penetration = 0;
    dFloat normalSpeed = 0;
    dFloat tangentSpeed[2] = {0, 0};
    Vec3 force{};
    Vec3 tangentDirection[2] = {Vec3{1, 0, 0}, Vec3{0, 0, 1}};
    dFloat softness = 0;
    dFloat elasticity = -1;
    dFloat staticFriction[2] = {-1, -1};
    dFloat kineticFriction[2] = {-1, -1};
    dFloat normalAcceleration = 0;
    dFloat tangentAcceleration[2] = {0, 0};
    // Accumulated normal and tangent impulses for sequential-impulse solving
    // and frame-to-frame warm starting.
    dFloat initialNormalVelocity = 0;
    dFloat accumulatedNormalImpulse = 0;
    dFloat accumulatedTangentImpulse[2] = {0, 0};
    bool frictionEnabled[2] = {true, true};
    int collisionId = 0;
    bool disabled = false;
    BodyImpl* bodyA = nullptr;
    BodyImpl* bodyB = nullptr;
};

struct ContactWarmStartEntry {
    std::uint64_t bodyAId = 0, bodyBId = 0;
    Vec3 localPointA{}, localPointB{};
    Vec3 normal{0, 1, 0};
    dFloat normalImpulse = 0;
    Vec3 tangentImpulseWorld{};
    Vec3 solvedForceWorld{};
};

struct MaterialPairImpl {
    int id0 = 0, id1 = 0;
    dFloat elasticity = 0.0f, staticFriction = 0.3f, kineticFriction = 0.3f, softness = 0.0f;
    // Newton tracks tangent friction enablement separately per tangent axis.
    bool frictionEnabled[2] = {true, true};
    bool collidable = true;
    bool continuous = true;
    void* userData = nullptr;
    NewtonContactBegin begin = nullptr;
    NewtonContactProcess process = nullptr;
    NewtonContactEnd end = nullptr;
};

struct MaterialViewImpl {
    WorldImpl* world = nullptr;
    MaterialPairImpl* pair = nullptr;
    ContactImpl* contact = nullptr;
    dFloat timestep = 0;
    bool disabled = false;
};

struct BodyImpl {
    // Drag of liquids for the current step, see NewtonBodyAddBuoyancyForce.
    dFloat linearViscosity = 0, angularViscosity = 0;
    WorldImpl* world = nullptr;
    CollisionImpl* collision = nullptr;
    std::uint64_t id = 0;
    Matrix matrix{};
    Vec3 velocity{}, omega{}, force{}, torque{}, centreOfMass{};
    dFloat mass = 0, inertia[3] = {0, 0, 0};
    // Public mass and inertia as supplied by the caller, kept separate from the
    // solver's clamped inertia tensor.
    dFloat publicMass = 0, publicInertia[3] = {0, 0, 0};
    bool massStaticSentinel = true;
    dFloat linearDamping = 0.01f;
    dFloat angularDamping[3] = {0.01f, 0.01f, 0.01f};
    int materialId = 0;

    // Active-world membership and equilibrium sleep are tracked independently:
    // UnfreezeBody restores active membership without clearing equilibrium,
    // which HPL's periodic gravity/enable updates rely on to keep resting
    // props asleep.

    int active = 1;
    int sleeping = 0;  // solver equilibrium (sleep) state
    Vec3 equilibriumForce{}, equilibriumTorque{};
    int autoFreeze = 1;
    int freezeFrames = 10;
    int freezeCounter = 0;

    // Stored in Newton's internal units (0.001 default; public getter scales by 10).
    // Sleep tests compare |v|^2 and |omega|^2 against 0.2 * threshold.
    
    dFloat freezeSpeed2 = 0.001f, freezeOmega2 = 0.001f;
    unsigned continuousCollision = 0;
    int coriolisMode = 0;
    Vec3 cachedAabbMin{}, cachedAabbMax{};
    bool jointRecursiveCollision = true;
    unsigned jointAttachmentCount = 0;  // cached count of attached joints for fast solver checks
    void* userData = nullptr;
    NewtonSetTransform transformCallback = nullptr;
    NewtonBodyDestructor destructorCallback = nullptr;
    NewtonBodyActivationState activationCallback = nullptr;
    NewtonApplyForceAndTorque forceCallback = nullptr;
};

enum class JointType { Ball, Hinge, Slider, Corkscrew, Universal, UpVector, User, Vehicle };
struct JointImpl {
    WorldImpl* world = nullptr;
    JointType type = JointType::Ball;
    BodyImpl* child = nullptr;
    BodyImpl* parent = nullptr;
    Vec3 pivot{};
    Vec3 childLocalPivot{}, parentLocalPivot{};
    Vec3 pin{0, 1, 0};
    Vec3 pin1{1, 0, 0};
    Vec3 childLocalAxis{0, 1, 0}, parentLocalAxis{0, 1, 0};
    Vec3 childLocalTangent{1, 0, 0}, parentLocalTangent{1, 0, 0};
    Vec3 baseWorldAxis{0, 1, 0}, baseWorldTangent{1, 0, 0};
    Matrix childReference{}, parentReference{};
    void* userData = nullptr;
    NewtonConstraintDestructor destructor = nullptr;
    NewtonBallCallBack ballCallback = nullptr;
    NewtonHingeCallBack hingeCallback = nullptr;
    NewtonSliderCallBack sliderCallback = nullptr;
    NewtonCorkscrewCallBack corkscrewCallback = nullptr;
    NewtonUniversalCallBack universalCallback = nullptr;
    int collisionState = 1;

    // Newton default joint stiffness.
    dFloat stiffness = 0.9f;
    dFloat angle = 0, position = 0;
    dFloat previousMeasuredAngle = 0, previousMeasuredPosition = 0;
    dFloat angularSpeed = 0, linearSpeed = 0;
    Vec3 force{};
    dFloat maxConeAngle = 0, maxTwistAngle = 0;
    dFloat requestedAcceleration = 0, requestedMinFriction = 0, requestedMaxFriction = 0;
    bool callbackLimitActive = false;
    unsigned activeCallbackMask = 0;
    dFloat activeLimitTargetSpeed[2] = {0, 0};
    dFloat activeLimitMinImp[2] = {0, 0};
    dFloat activeLimitMaxImp[2] = {0, 0};
    dFloat activeLimitAccumImp[2] = {0, 0};
};

struct WorldImpl {
    std::vector<BodyImpl*> bodies;
    std::unordered_set<CollisionImpl*> collisions;
    std::vector<JointImpl*> joints;
    std::unordered_map<std::uint64_t, MaterialPairImpl> materialPairs;
    void* userData = nullptr;
    NewtonBodyLeaveWorld leaveWorld = nullptr;
    Vec3 worldMin{-100, -100, -100}, worldMax{100, 100, 100};

    // Populated once NewtonUpdate executes at least one internal step.
    dFloat timestep = 0.0f;
    dFloat minimumFrameRate = 1.0f / 60.0f;

    // Solver mode, friction mode, and platform architecture setting are stored
    // independently to match the Newton 1.53 world API.
    int solverModel = 0, frictionModel = 0, platformArchitecture = 1, nextMaterialId = 1;
    std::uint64_t nextBodyId = 1;
    std::uint64_t updateCount = 0;
    
    // Persistent contact cache storing compact feature and impulse data so
    // resting contacts can be warm-started across consecutive steps.
    std::vector<ContactWarmStartEntry> contactWarmStart;
    
    // Per-substep CCD diagnostic counters (used when tracing is enabled).
    std::uint64_t ccdPairAttempts = 0, ccdSamples = 0, ccdRefinementSamples = 0;
    int ccdMaxSamplesUsed = 0;
};

static WorldImpl* worldOf(const NewtonWorld* p) {
    return reinterpret_cast<WorldImpl*>(const_cast<NewtonWorld*>(p));
}

static BodyImpl* bodyOf(const NewtonBody* p) {
    return reinterpret_cast<BodyImpl*>(const_cast<NewtonBody*>(p));
}

static CollisionImpl* collisionOf(const NewtonCollision* p) {
    return reinterpret_cast<CollisionImpl*>(const_cast<NewtonCollision*>(p));
}

static JointImpl* jointOf(const NewtonJoint* p) {
    return reinterpret_cast<JointImpl*>(const_cast<NewtonJoint*>(p));
}

static ContactImpl* contactOf(const NewtonContact* p) {
    return reinterpret_cast<ContactImpl*>(const_cast<NewtonContact*>(p));
}

static MaterialViewImpl* materialOf(const NewtonMaterial* p) {
    return reinterpret_cast<MaterialViewImpl*>(const_cast<NewtonMaterial*>(p));
}

static NewtonWorld* worldHandle(WorldImpl* p) {
    return reinterpret_cast<NewtonWorld*>(p);
}

static NewtonBody* bodyHandle(BodyImpl* p) {
    return reinterpret_cast<NewtonBody*>(p);
}

static NewtonCollision* collisionHandle(CollisionImpl* p) {
    return reinterpret_cast<NewtonCollision*>(p);
}

static NewtonJoint* jointHandle(JointImpl* p) {
    return reinterpret_cast<NewtonJoint*>(p);
}

// Branch-ordered clamp matching Newton 1.53 material setters (NaN maps to hi).
static dFloat materialClamp(dFloat value, dFloat low, dFloat high) {
    if (value < low)
        return low;
    return value <= high ? value : high;
}

static dFloat legacyAbsolute(dFloat value) {
    return value < 0 ? -value : value;
}

static dFloat unitDamping(dFloat value) {
    if (!(value >= 0))
        return 0;
    return value > 1 ? static_cast<dFloat>(1) : value;
}

static std::uint64_t materialKey(int a, int b) {
    const std::uint32_t lo = static_cast<std::uint32_t>(std::min(a, b));
    const std::uint32_t hi = static_cast<std::uint32_t>(std::max(a, b));
    return (static_cast<std::uint64_t>(lo) << 32) | hi;
}

static MaterialPairImpl& materialPair(WorldImpl* w, int a, int b) {
    auto key = materialKey(a, b);
    auto it = w->materialPairs.find(key);
    if (it == w->materialPairs.end()) {
        MaterialPairImpl p;
        p.id0 = std::min(a, b);
        p.id1 = std::max(a, b);
        it = w->materialPairs.emplace(key, p).first;
    }
    return it->second;
}

static void retainCollision(CollisionImpl* c) {
    if (c)
        ++c->references;
}

static void releaseCollisionImpl(CollisionImpl* c);
static CollisionImpl* newCollision(WorldImpl* w, ShapeType t, const dFloat* offset) {
    if (!w)
        return nullptr;
    auto* c = new (std::nothrow) CollisionImpl();
    if (!c)
        return nullptr;
    c->world = w;
    c->type = t;
    if (offset)
        c->offset = Matrix(offset);
    w->collisions.insert(c);
    return c;
}

static void releaseCollisionImpl(CollisionImpl* c) {
    if (!c)
        return;
    if (--c->references > 0)
        return;
    WorldImpl* w = c->world;
    if (w)
        w->collisions.erase(c);
    for (auto* child : c->children)
        releaseCollisionImpl(child);
    delete c;
}

static Vec3 bodyPosition(const BodyImpl* b) {
    return {b->matrix.m[12], b->matrix.m[13], b->matrix.m[14]};
}

static void setBodyPosition(BodyImpl* b, const Vec3& p) {
    b->matrix.m[12] = p.x;
    b->matrix.m[13] = p.y;
    b->matrix.m[14] = p.z;
}

static Matrix shapeMatrix(const BodyImpl* b, const CollisionImpl* c) {
    return c ? multiply(b->matrix, c->offset) : b->matrix;
}

static Vec3 shapeCenter(const CollisionImpl* c, const Matrix& m) {
    (void)c;
    return Vec3{m.m[12], m.m[13], m.m[14]};
}

static Vec3 halfExtents(const CollisionImpl* c) {
    if (!c)
        return {};
    switch (c->type) {
    case ShapeType::Sphere:
        return {std::abs(c->size.x), std::abs(c->size.y), std::abs(c->size.z)};
    case ShapeType::Box:
        return {std::abs(c->size.x) * 0.5f, std::abs(c->size.y) * 0.5f, std::abs(c->size.z) * 0.5f};
    case ShapeType::Capsule:
    case ShapeType::Cylinder: {
        
        // Newton 1.53 aligns cylinders and capsules along local X (HPL1 rotates
        // character colliders +90 deg around Z to stand them upright).
        const dFloat r = std::abs(c->size.x), h = std::abs(c->size.y) * 0.5f;
        return {std::max(r, h), r, r};
    }
    case ShapeType::Tree: {
        Vec3 lo{std::numeric_limits<dFloat>::max(), std::numeric_limits<dFloat>::max(),
                std::numeric_limits<dFloat>::max()};
        Vec3 hi{-lo.x, -lo.y, -lo.z};
        for (const auto& t : c->triangles)
            for (const Vec3* v : {&t.a, &t.b, &t.c}) {
                lo.x = std::min(lo.x, v->x);
                lo.y = std::min(lo.y, v->y);
                lo.z = std::min(lo.z, v->z);
                hi.x = std::max(hi.x, v->x);
                hi.y = std::max(hi.y, v->y);
                hi.z = std::max(hi.z, v->z);
            }
        if (c->triangles.empty())
            return {};
        return (hi - lo) * 0.5f;
    }
    case ShapeType::Compound: {
        Vec3 ext{};
        for (auto* child : c->children) {
            Vec3 childExt = halfExtents(child);
            const Matrix cm = child ? child->offset : Matrix{};
            Vec3 rotated{std::abs(cm.m[0]) * childExt.x + std::abs(cm.m[4]) * childExt.y +
                             std::abs(cm.m[8]) * childExt.z,
                         std::abs(cm.m[1]) * childExt.x + std::abs(cm.m[5]) * childExt.y +
                             std::abs(cm.m[9]) * childExt.z,
                         std::abs(cm.m[2]) * childExt.x + std::abs(cm.m[6]) * childExt.y +
                             std::abs(cm.m[10]) * childExt.z};
            const Vec3 center{cm.m[12], cm.m[13], cm.m[14]};
            ext.x = std::max(ext.x, std::abs(center.x) + rotated.x);
            ext.y = std::max(ext.y, std::abs(center.y) + rotated.y);
            ext.z = std::max(ext.z, std::abs(center.z) + rotated.z);
        }
        return ext;
    }
    default:
        return {};
    }
}

static dFloat supportRadius(const CollisionImpl* c, const Matrix& m, const Vec3& n) {
    if (!c)
        return 0;
    switch (c->type) {
    case ShapeType::Sphere: {
        const Vec3 r{std::abs(c->size.x), std::abs(c->size.y), std::abs(c->size.z)};
        return std::sqrt((r.x * dot(n, Vec3{m.m[0], m.m[1], m.m[2]})) *
                             (r.x * dot(n, Vec3{m.m[0], m.m[1], m.m[2]})) +
                         (r.y * dot(n, Vec3{m.m[4], m.m[5], m.m[6]})) *
                             (r.y * dot(n, Vec3{m.m[4], m.m[5], m.m[6]})) +
                         (r.z * dot(n, Vec3{m.m[8], m.m[9], m.m[10]})) *
                             (r.z * dot(n, Vec3{m.m[8], m.m[9], m.m[10]})));
    }
    case ShapeType::Box: {
        const Vec3 e = halfExtents(c);
        return std::abs(dot(n, Vec3{m.m[0], m.m[1], m.m[2]})) * e.x +
               std::abs(dot(n, Vec3{m.m[4], m.m[5], m.m[6]})) * e.y +
               std::abs(dot(n, Vec3{m.m[8], m.m[9], m.m[10]})) * e.z;
    }
    case ShapeType::Capsule: {
        const dFloat r = std::abs(c->size.x),
                     halfCylinder = std::max<dFloat>(0, std::abs(c->size.y) * 0.5f - r);
        return r + halfCylinder * std::abs(dot(n, Vec3{m.m[0], m.m[1], m.m[2]}));
    }
    case ShapeType::Cylinder: {
        const dFloat r = std::abs(c->size.x), h = std::abs(c->size.y) * 0.5f;
        const dFloat axial = std::abs(dot(n, Vec3{m.m[0], m.m[1], m.m[2]}));
        return h * axial + r * std::sqrt(std::max<dFloat>(0, 1 - axial * axial));
    }
    case ShapeType::Compound: {
        dFloat r = 0;
        for (auto* child : c->children) {
            const Matrix cm = multiply(m, child->offset);
            r = std::max(r, length(shapeCenter(child, cm) - shapeCenter(c, m)) +
                                supportRadius(child, cm, n));
        }
        return r;
    }
    case ShapeType::Tree:
        return 0;
    default:
        return 0;
    }
}

static Vec3 inverseTransformDirection(const Matrix& m, const Vec3& p) {
    return {dot(p, Vec3{m.m[0], m.m[1], m.m[2]}), dot(p, Vec3{m.m[4], m.m[5], m.m[6]}),
            dot(p, Vec3{m.m[8], m.m[9], m.m[10]})};
}

static Vec3 worldCenterOfMass(const BodyImpl* b) {
    return b ? transformPoint(b->matrix, b->centreOfMass) : Vec3{};
}

static Vec3 inverseInertiaWorldRaw(const BodyImpl* b, const Vec3& worldTorque) {
    if (!b || b->mass <= kEpsilon)
        return {};
    const Vec3 local = inverseTransformDirection(b->matrix, worldTorque);
    const Vec3 localAcceleration{b->inertia[0] > kEpsilon ? local.x / b->inertia[0] : 0,
                                 b->inertia[1] > kEpsilon ? local.y / b->inertia[1] : 0,
                                 b->inertia[2] > kEpsilon ? local.z / b->inertia[2] : 0};
    return transformDirection(b->matrix, localAcceleration);
}

static Vec3 inverseInertiaWorld(const BodyImpl* b, const Vec3& worldTorque) {
    if (!b || !b->active || b->sleeping)
        return {};
    return inverseInertiaWorldRaw(b, worldTorque);
}

static void applyAngularImpulse(BodyImpl* b, const Vec3& angularImpulse) {
    if (!b || b->mass <= kEpsilon || !b->active || b->sleeping)
        return;
    
        // Internal constraint impulses must not wake the body or reset its
    // auto-freeze timer; sleep is evaluated from the resulting island motion.
    b->omega += inverseInertiaWorld(b, angularImpulse);
}

static dFloat inverseMass(const BodyImpl* b) {
    return b && b->mass > kEpsilon && b->active && !b->sleeping ? static_cast<dFloat>(1) / b->mass
                                                                : 0;
}

static Vec3 pointVelocity(const BodyImpl* b, const Vec3& point) {
    return b ? b->velocity + cross(b->omega, point - worldCenterOfMass(b)) : Vec3{};
}

static void applyImpulseAtPoint(BodyImpl* b, const Vec3& impulse, const Vec3& point) {
    if (!b || inverseMass(b) <= 0)
        return;
    b->velocity += impulse * inverseMass(b);
    applyAngularImpulse(b, cross(point - worldCenterOfMass(b), impulse));
    
    // Internal solver impulses leave the auto-freeze state untouched.
    b->sleeping = 0;
}

static void includeAabbPoint(const Vec3& p, Vec3& lo, Vec3& hi) {
    lo.x = std::min(lo.x, p.x);
    lo.y = std::min(lo.y, p.y);
    lo.z = std::min(lo.z, p.z);
    hi.x = std::max(hi.x, p.x);
    hi.y = std::max(hi.y, p.y);
    hi.z = std::max(hi.z, p.z);
}

static bool aabbOverlap(const Vec3& aMin, const Vec3& aMax, const Vec3& bMin, const Vec3& bMax) {
    return aMax.x >= bMin.x && aMin.x <= bMax.x && aMax.y >= bMin.y && aMin.y <= bMax.y &&
           aMax.z >= bMin.z && aMin.z <= bMax.z;
}

static Vec3 triangleCentroid(const Triangle& tri) {
    return (tri.a + tri.b + tri.c) / static_cast<dFloat>(3);
}

static void triangleBounds(const Triangle& tri, Vec3& lo, Vec3& hi) {
    const dFloat inf = std::numeric_limits<dFloat>::max();
    lo = Vec3{inf, inf, inf};
    hi = Vec3{-inf, -inf, -inf};
    includeAabbPoint(tri.a, lo, hi);
    includeAabbPoint(tri.b, lo, hi);
    includeAabbPoint(tri.c, lo, hi);
}

static int buildTreeBvhNode(CollisionImpl* tree, std::size_t first, std::size_t last) {
    const int nodeIndex = static_cast<int>(tree->treeBvhNodes.size());
    tree->treeBvhNodes.emplace_back();
    TreeBvhNode node;
    const dFloat inf = std::numeric_limits<dFloat>::max();
    node.minimum = Vec3{inf, inf, inf};
    node.maximum = Vec3{-inf, -inf, -inf};
    node.first = first;
    node.count = last - first;
    for (std::size_t i = first; i < last; i++) {
        Vec3 lo, hi;
        triangleBounds(tree->triangles[tree->treeTriangleOrder[i]], lo, hi);
        includeAabbPoint(lo, node.minimum, node.maximum);
        includeAabbPoint(hi, node.minimum, node.maximum);
    }
    if (last - first > 8) {
        const Vec3 size = node.maximum - node.minimum;
        const int axis = (size.x >= size.y && size.x >= size.z) ? 0 : ((size.y >= size.z) ? 1 : 2);
        const std::size_t middle = first + (last - first) / 2;
        std::nth_element(tree->treeTriangleOrder.begin() + static_cast<std::ptrdiff_t>(first),
                         tree->treeTriangleOrder.begin() + static_cast<std::ptrdiff_t>(middle),
                         tree->treeTriangleOrder.begin() + static_cast<std::ptrdiff_t>(last),
                         [tree, axis](std::size_t lhs, std::size_t rhs) {
                             const Vec3 a = triangleCentroid(tree->triangles[lhs]);
                             const Vec3 b = triangleCentroid(tree->triangles[rhs]);
                             return axis == 0 ? a.x < b.x : (axis == 1 ? a.y < b.y : a.z < b.z);
                         });
        node.left = buildTreeBvhNode(tree, first, middle);
        node.right = buildTreeBvhNode(tree, middle, last);
        node.count = 0;
    }
    tree->treeBvhNodes[static_cast<std::size_t>(nodeIndex)] = node;
    return nodeIndex;
}

static void buildTreeBvh(CollisionImpl* tree) {
    if (!tree || tree->type != ShapeType::Tree)
        return;
    tree->treeBvhNodes.clear();
    tree->treeTriangleOrder.resize(tree->triangles.size());
    std::iota(tree->treeTriangleOrder.begin(), tree->treeTriangleOrder.end(), std::size_t{0});
    tree->treeBoundsValid = !tree->triangles.empty();
    if (tree->triangles.empty()) {
        tree->treeBoundsMin = Vec3{};
        tree->treeBoundsMax = Vec3{};
        return;
    }
    if (!tree->treeTriangleOrder.empty()) {
        buildTreeBvhNode(tree, 0, tree->treeTriangleOrder.size());
        tree->treeBoundsMin = tree->treeBvhNodes[0].minimum;
        tree->treeBoundsMax = tree->treeBvhNodes[0].maximum;
    }
}

static bool collisionAabb(const CollisionImpl* c, const Matrix& m, Vec3& lo, Vec3& hi) {
    if (!c || c->type == ShapeType::Null)
        return false;
    if (c->type == ShapeType::Compound) {
        bool any = false;
        for (const auto* child : c->children)
            any = collisionAabb(child, multiply(m, child->offset), lo, hi) || any;
        return any;
    }
    if (c->type == ShapeType::Tree) {
        if (c->triangles.empty())
            return false;
        if (c->treeBoundsValid) {
            // Transform the cached local mesh bounds instead of scanning all triangles.
            const Vec3& bmin = c->treeBoundsMin;
            const Vec3& bmax = c->treeBoundsMax;
            for (int mask = 0; mask < 8; mask++) {
                const Vec3 corner{(mask & 1) ? bmax.x : bmin.x, (mask & 2) ? bmax.y : bmin.y,
                                  (mask & 4) ? bmax.z : bmin.z};
                includeAabbPoint(transformPoint(m, corner), lo, hi);
            }
        } else {
            for (const auto& tri : c->triangles) {
                includeAabbPoint(transformPoint(m, tri.a), lo, hi);
                includeAabbPoint(transformPoint(m, tri.b), lo, hi);
                includeAabbPoint(transformPoint(m, tri.c), lo, hi);
            }
        }
        return true;
    }
    const Vec3 center = shapeCenter(c, m);
    const Vec3 ext{supportRadius(c, m, Vec3{1, 0, 0}), supportRadius(c, m, Vec3{0, 1, 0}),
                   supportRadius(c, m, Vec3{0, 0, 1})};
    includeAabbPoint(center - ext, lo, hi);
    includeAabbPoint(center + ext, lo, hi);
    return true;
}

static void queryTreeBvhNode(const CollisionImpl* tree, int nodeIndex, const Vec3& queryMin,
                             const Vec3& queryMax, std::vector<std::size_t>& results) {
    if (!tree || nodeIndex < 0 || static_cast<std::size_t>(nodeIndex) >= tree->treeBvhNodes.size())
        return;
    const TreeBvhNode& node = tree->treeBvhNodes[static_cast<std::size_t>(nodeIndex)];
    if (!aabbOverlap(node.minimum, node.maximum, queryMin, queryMax))
        return;
    if (node.left < 0 && node.right < 0) {
        const std::size_t last = std::min(tree->treeTriangleOrder.size(), node.first + node.count);
        for (std::size_t i = node.first; i < last; i++)
            results.push_back(tree->treeTriangleOrder[i]);
        return;
    }
    queryTreeBvhNode(tree, node.left, queryMin, queryMax, results);
    queryTreeBvhNode(tree, node.right, queryMin, queryMax, results);
}

static void queryTreeTriangles(const CollisionImpl* tree, const Matrix& treeMatrix,
                               const CollisionImpl* primitive, const Matrix& primitiveMatrix,
                               std::vector<std::size_t>& results) {
    results.clear();
    if (!tree || tree->type != ShapeType::Tree || tree->triangles.empty())
        return;
    if (tree->treeBvhNodes.empty() || !tree->treeBoundsValid) {
        results.resize(tree->triangles.size());
        std::iota(results.begin(), results.end(), std::size_t{0});
        return;
    }
    const dFloat inf = std::numeric_limits<dFloat>::max();
    Vec3 worldMin{inf, inf, inf}, worldMax{-inf, -inf, -inf};
    if (!collisionAabb(primitive, primitiveMatrix, worldMin, worldMax))
        return;
    // Compute a conservative tree-local AABB by transforming all 8 world AABB corners.
    Vec3 localMin{inf, inf, inf}, localMax{-inf, -inf, -inf};
    for (int mask = 0; mask < 8; mask++) {
        const Vec3 corner{(mask & 1) ? worldMax.x : worldMin.x,
                          (mask & 2) ? worldMax.y : worldMin.y,
                          (mask & 4) ? worldMax.z : worldMin.z};
        includeAabbPoint(inverseTransformPoint(treeMatrix, corner), localMin, localMax);
    }
    const dFloat padding = static_cast<dFloat>(0.002);
    localMin -= Vec3{padding, padding, padding};
    localMax += Vec3{padding, padding, padding};
    queryTreeBvhNode(tree, 0, localMin, localMax, results);
}

static bool bodyAabb(const BodyImpl* b, Vec3& lo, Vec3& hi) {
    if (!b || !b->collision)
        return false;
    const dFloat inf = std::numeric_limits<dFloat>::max();
    lo = Vec3{inf, inf, inf};
    hi = Vec3{-inf, -inf, -inf};
    if (!collisionAabb(b->collision, shapeMatrix(b, b->collision), lo, hi))
        return false;
    return true;
}

static Vec3 closestPointTriangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const dFloat d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0)
        return a;
    const Vec3 bp = p - b;
    const dFloat d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3)
        return b;
    const dFloat vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0)
        return a + ab * (d1 / (d1 - d3));
    const Vec3 cp = p - c;
    const dFloat d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6)
        return c;
    const dFloat vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0)
        return a + ac * (d2 / (d2 - d6));
    const dFloat va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const dFloat denom = 1.0f / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}

struct CollisionResult {
    Vec3 point{}, normal{0, 1, 0};
    dFloat penetration = 0;
    int attribute = 0;
};
static Vec3 matrixAxis(const Matrix& m, int axis) {
    const int i = axis * 4;
    return Vec3{m.m[i], m.m[i + 1], m.m[i + 2]};
}

static Matrix rotationOnly(const Matrix& src) {
    Matrix r;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r.m[i * 4 + j] = src.m[i * 4 + j];
    r.m[3] = r.m[7] = r.m[11] = 0;
    r.m[12] = r.m[13] = r.m[14] = 0;
    r.m[15] = 1;
    return r;
}

static Matrix multiplyRotation(const Matrix& a, const Matrix& b) {
    Matrix r;
    for (int col = 0; col < 3; col++) {
        const Vec3 v = transformDirection(a, matrixAxis(b, col));
        r.m[col * 4] = v.x;
        r.m[col * 4 + 1] = v.y;
        r.m[col * 4 + 2] = v.z;
        r.m[col * 4 + 3] = 0;
    }
    r.m[12] = r.m[13] = r.m[14] = 0;
    r.m[15] = 1;
    return r;
}

static Matrix transposeRotation(const Matrix& a) {
    Matrix r;
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++)
            r.m[col * 4 + row] = a.m[row * 4 + col];
    r.m[12] = r.m[13] = r.m[14] = 0;
    r.m[15] = 1;
    return r;
}

static Vec3 rotationToEulerXYZ(const Matrix& r) {
    // Stable XYZ decomposition for orthonormal rotation matrices.
    const dFloat sy = std::max<dFloat>(-1, std::min<dFloat>(1, -r.m[2]));
    Vec3 e;
    e.y = std::asin(sy);
    if (std::abs(std::cos(e.y)) > static_cast<dFloat>(1.0e-5)) {
        e.x = std::atan2(r.m[6], r.m[10]);
        e.z = std::atan2(r.m[1], r.m[0]);
    } else {
        e.x = std::atan2(-r.m[9], r.m[5]);
        e.z = 0;
    }
    return e;
}

static Vec3 relativeEuler(const BodyImpl* child, const BodyImpl* parent,
                          const Matrix& childReference, const Matrix& parentReference) {
    if (!child)
        return {};
    const Matrix currentChild = rotationOnly(child->matrix);
    const Matrix currentParent = parent ? rotationOnly(parent->matrix) : Matrix{};
    const Matrix referenceRel =
        multiplyRotation(transposeRotation(parentReference), childReference);
    const Matrix currentRel = multiplyRotation(transposeRotation(currentParent), currentChild);
    const Matrix delta = multiplyRotation(transposeRotation(referenceRel), currentRel);
    return rotationToEulerXYZ(delta);
}

static dFloat signedPlanarAngle(const Vec3& axis, const Vec3& from, const Vec3& to) {
    const Vec3 a = normalized(axis);
    const Vec3 u = normalized(from - a * dot(from, a), Vec3{1, 0, 0});
    const Vec3 v = normalized(to - a * dot(to, a), u);
    return std::atan2(dot(a, cross(u, v)), dot(u, v));
}

static bool uniformSphere(const CollisionImpl* c, dFloat* radius) {
    if (!c || c->type != ShapeType::Sphere)
        return false;
    const dFloat rx = std::abs(c->size.x);
    const dFloat ry = std::abs(c->size.y);
    const dFloat rz = std::abs(c->size.z);
    if (std::abs(rx - ry) > static_cast<dFloat>(1.0e-5) ||
        std::abs(rx - rz) > static_cast<dFloat>(1.0e-5))
        return false;
    if (radius)
        *radius = rx;
    return true;
}

static Vec3 supportPoint(const CollisionImpl* c, const Matrix& m, const Vec3& direction) {
    if (!c)
        return shapeCenter(c, m);
    const Vec3 center = shapeCenter(c, m);
    const Vec3 ax = matrixAxis(m, 0);
    const Vec3 ay = matrixAxis(m, 1);
    const Vec3 az = matrixAxis(m, 2);
    const Vec3 localDir{dot(direction, ax), dot(direction, ay), dot(direction, az)};
    switch (c->type) {
    case ShapeType::Sphere: {
        const dFloat rx = std::abs(c->size.x), ry = std::abs(c->size.y), rz = std::abs(c->size.z);
        const dFloat den =
            std::sqrt(rx * rx * localDir.x * localDir.x + ry * ry * localDir.y * localDir.y +
                      rz * rz * localDir.z * localDir.z);
        if (den <= kEpsilon)
            return center;
        const Vec3 local{rx * rx * localDir.x / den, ry * ry * localDir.y / den,
                         rz * rz * localDir.z / den};
        return transformPoint(m, local);
    }
    case ShapeType::Box: {
        const Vec3 e = halfExtents(c);
        return center + ax * (localDir.x >= 0 ? e.x : -e.x) + ay * (localDir.y >= 0 ? e.y : -e.y) +
               az * (localDir.z >= 0 ? e.z : -e.z);
    }
    case ShapeType::Capsule: {
        const dFloat r = std::abs(c->size.x);
        const dFloat halfSegment = std::max<dFloat>(0, std::abs(c->size.y) * 0.5f - r);
        const Vec3 sphereOffset = normalized(direction, ax) * r;
        return center + ax * (localDir.x >= 0 ? halfSegment : -halfSegment) + sphereOffset;
    }
    case ShapeType::Cylinder: {
        const dFloat r = std::abs(c->size.x);
        const dFloat h = std::abs(c->size.y) * 0.5f;
        const dFloat radial = std::sqrt(localDir.y * localDir.y + localDir.z * localDir.z);
        const dFloat y = radial > kEpsilon ? r * localDir.y / radial : 0;
        const dFloat z = radial > kEpsilon ? r * localDir.z / radial : 0;
        return center + ax * (localDir.x >= 0 ? h : -h) + ay * y + az * z;
    }
    case ShapeType::Compound: {
        Vec3 best = center;
        dFloat bestDot = -std::numeric_limits<dFloat>::max();
        for (auto* child : c->children) {
            const Vec3 q = supportPoint(child, multiply(m, child->offset), direction);
            const dFloat projection = dot(q, direction);
            if (projection > bestDot) {
                bestDot = projection;
                best = q;
            }
        }
        return best;
    }
    default:
        return center;
    }
}

static void appendContactUnique(std::vector<CollisionResult>& contacts,
                                const CollisionResult& candidate, std::size_t limit);

// Double-precision vector helpers for GJK/EPA numerical stability on curved
// primitives (cylinders, capsules, ellipsoids) and thin triangle meshes.
struct Vec3d {
    double x = 0, y = 0, z = 0;
    Vec3d() = default;
    Vec3d(double ax, double ay, double az) : x(ax), y(ay), z(az) {
    }
    explicit Vec3d(const Vec3& v) : x(v.x), y(v.y), z(v.z) {
    }
    Vec3 toVec3() const {
        return {static_cast<dFloat>(x), static_cast<dFloat>(y), static_cast<dFloat>(z)};
    }
    Vec3d operator+(const Vec3d& b) const {
        return {x + b.x, y + b.y, z + b.z};
    }
    Vec3d operator-(const Vec3d& b) const {
        return {x - b.x, y - b.y, z - b.z};
    }
    Vec3d operator-() const {
        return {-x, -y, -z};
    }
    Vec3d operator*(double s) const {
        return {x * s, y * s, z * s};
    }
};
static double dotD(const Vec3d& a, const Vec3d& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static Vec3d crossD(const Vec3d& a, const Vec3d& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

static double length2D(const Vec3d& v) {
    return dotD(v, v);
}

static double lengthD(const Vec3d& v) {
    return std::sqrt(std::max(0.0, length2D(v)));
}

static Vec3d normalizedD(const Vec3d& v, const Vec3d& fallback = Vec3d{0, 1, 0}) {
    const double n = lengthD(v);
    return n > 1.0e-12 ? v * (1.0 / n) : fallback;
}

static Vec3d anyPerpendicularD(const Vec3d& v) {
    const Vec3d axis = std::abs(v.x) < 0.8 ? Vec3d{1, 0, 0} : Vec3d{0, 1, 0};
    return normalizedD(crossD(v, axis), Vec3d{0, 0, 1});
}

static Vec3d supportPointPrimitiveD(const CollisionImpl* c, const Matrix& m,
                                    const Vec3d& direction) {
    const Vec3d center(shapeCenter(c, m));
    if (!c)
        return center;
    const Vec3d ax(matrixAxis(m, 0));
    const Vec3d ay(matrixAxis(m, 1));
    const Vec3d az(matrixAxis(m, 2));
    const double lx = dotD(direction, ax);
    const double ly = dotD(direction, ay);
    const double lz = dotD(direction, az);
    switch (c->type) {
    case ShapeType::Sphere: {
        const double rx = std::abs(static_cast<double>(c->size.x));
        const double ry = std::abs(static_cast<double>(c->size.y));
        const double rz = std::abs(static_cast<double>(c->size.z));
        const double den = std::sqrt(rx * rx * lx * lx + ry * ry * ly * ly + rz * rz * lz * lz);
        if (den <= 1.0e-12)
            return center;
        return center + ax * (rx * rx * lx / den) + ay * (ry * ry * ly / den) +
               az * (rz * rz * lz / den);
    }
    case ShapeType::Box: {
        const double ex = std::abs(static_cast<double>(c->size.x)) * 0.5;
        const double ey = std::abs(static_cast<double>(c->size.y)) * 0.5;
        const double ez = std::abs(static_cast<double>(c->size.z)) * 0.5;
        return center + ax * (lx >= 0.0 ? ex : -ex) + ay * (ly >= 0.0 ? ey : -ey) +
               az * (lz >= 0.0 ? ez : -ez);
    }
    case ShapeType::Capsule: {
        const double r = std::abs(static_cast<double>(c->size.x));
        const double halfSegment =
            std::max(0.0, std::abs(static_cast<double>(c->size.y)) * 0.5 - r);
        const Vec3d dirUnit = normalizedD(direction, ax);
        return center + ax * (lx >= 0.0 ? halfSegment : -halfSegment) + dirUnit * r;
    }
    case ShapeType::Cylinder: {
        const double r = std::abs(static_cast<double>(c->size.x));
        const double h = std::abs(static_cast<double>(c->size.y)) * 0.5;
        const double radial = std::sqrt(ly * ly + lz * lz);
        const double y = radial > 1.0e-12 ? r * ly / radial : 0.0;
        const double z = radial > 1.0e-12 ? r * lz / radial : 0.0;
        return center + ax * (lx >= 0.0 ? h : -h) + ay * y + az * z;
    }
    default:
        return center;
    }
}

struct MinkowskiSupport {
    Vec3d p{};  // a - b
    Vec3d a{};
    Vec3d b{};
};

template <typename SupportA, typename SupportB>
static MinkowskiSupport makeMinkowskiSupport(const SupportA& supA, const SupportB& supB,
                                             const Vec3d& dir) {
    const Vec3d d = normalizedD(dir, Vec3d{1, 0, 0});
    const Vec3d pa = supA(d);
    const Vec3d pb = supB(-d);
    return {pa - pb, pa, pb};
}

static bool gjkUpdateSimplex(MinkowskiSupport s[4], int& n, Vec3d& dir) {
    constexpr double kEps = 1.0e-12;
    if (n == 2) {
        const Vec3d& a = s[0].p;
        const Vec3d& b = s[1].p;
        const Vec3d ab = b - a;
        const Vec3d ao = -a;
        if (dotD(ab, ao) > 0.0) {
            dir = crossD(crossD(ab, ao), ab);
            if (length2D(dir) <= kEps)
                dir = anyPerpendicularD(ab);
        } else {
            n = 1;
            dir = ao;
        }
        return false;
    }
    if (n == 3) {
        const Vec3d& a = s[0].p;
        const Vec3d& b = s[1].p;
        const Vec3d& c = s[2].p;
        const Vec3d ab = b - a;
        const Vec3d ac = c - a;
        const Vec3d ao = -a;
        const Vec3d abc = crossD(ab, ac);
        if (dotD(crossD(abc, ac), ao) > 0.0) {
            if (dotD(ac, ao) > 0.0) {
                s[1] = s[2];
                n = 2;
                dir = crossD(crossD(ac, ao), ac);
                if (length2D(dir) <= kEps)
                    dir = anyPerpendicularD(ac);
            } else {
                n = 2;
                return gjkUpdateSimplex(s, n, dir);
            }
        } else if (dotD(crossD(ab, abc), ao) > 0.0) {
            n = 2;
            return gjkUpdateSimplex(s, n, dir);
        } else {
            if (dotD(abc, ao) > 0.0) {
                dir = abc;
            } else {
                std::swap(s[1], s[2]);
                dir = -abc;
            }
        }
        return false;
    }
    if (n == 4) {
        const Vec3d& a = s[0].p;
        const Vec3d& b = s[1].p;
        const Vec3d& c = s[2].p;
        const Vec3d& d = s[3].p;
        const Vec3d ab = b - a, ac = c - a, ad = d - a, ao = -a;
        const Vec3d abc = crossD(ab, ac);
        const Vec3d acd = crossD(ac, ad);
        const Vec3d adb = crossD(ad, ab);
        if (dotD(abc, ao) > 0.0) {
            n = 3;
            return gjkUpdateSimplex(s, n, dir);
        }
        if (dotD(acd, ao) > 0.0) {
            s[1] = s[2];
            s[2] = s[3];
            n = 3;
            return gjkUpdateSimplex(s, n, dir);
        }
        if (dotD(adb, ao) > 0.0) {
            s[2] = s[1];
            s[1] = s[3];
            n = 3;
            return gjkUpdateSimplex(s, n, dir);
        }
        return true;
    }
    return false;
}

template <typename SupportA, typename SupportB>
static bool gjkIntersect(const SupportA& supA, const SupportB& supB, const Vec3d& initialDir,
                         MinkowskiSupport simplex[4], int& simplexSize) {
    Vec3d dir = length2D(initialDir) > 1.0e-12 ? initialDir : Vec3d{1, 0, 0};
    simplex[0] = makeMinkowskiSupport(supA, supB, dir);
    simplexSize = 1;
    if (length2D(simplex[0].p) <= 1.0e-12)
        return true;
    dir = -simplex[0].p;
    for (int iter = 0; iter < 48; ++iter) {
        if (length2D(dir) <= 1.0e-12)
            return true;
        const MinkowskiSupport next = makeMinkowskiSupport(supA, supB, dir);
        if (dotD(next.p, dir) < -1.0e-10)
            return false;
        // Guard against stalled duplicate support vertices on curved boundaries.
        bool duplicate = false;
        for (int i = 0; i < simplexSize; ++i) {
            if (length2D(next.p - simplex[i].p) <= 1.0e-12) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            if (simplexSize == 4)
                return dotD(next.p, dir) >= 0.0;
            // Check whether the origin lies on the current 1D/2D simplex (e.g.,
            // axis-aligned cylinder vs box when initialDir is purely axial/radial).
            if (simplexSize == 2) {
                const Vec3d ab = simplex[1].p - simplex[0].p;
                const double denom = length2D(ab);
                const double t = denom > 1.0e-12
                                     ? std::max(0.0, std::min(1.0, dotD(-simplex[0].p, ab) / denom))
                                     : 0.0;
                const Vec3d closest = simplex[0].p + ab * t;
                return length2D(closest) <= 1.0e-10;
            }
            if (simplexSize == 3) {
                const Vec3d& a = simplex[0].p;
                const Vec3d& b = simplex[1].p;
                const Vec3d& c = simplex[2].p;
                const Vec3d ab = b - a, ac = c - a;
                const Vec3d n = crossD(ab, ac);
                const double nLen2 = length2D(n);
                if (nLen2 > 1.0e-12) {
                    const double planeDist = std::abs(dotD(a, n)) / std::sqrt(nLen2);
                    if (planeDist <= 1.0e-5) {
                        // Project origin onto plane of (a,b,c) and test inside triangle.
                        const Vec3d p = -n * (dotD(-a, n) / nLen2);
                        const bool s0 = dotD(crossD(b - a, p - a), n) >= -1.0e-9;
                        const bool s1 = dotD(crossD(c - b, p - b), n) >= -1.0e-9;
                        const bool s2 = dotD(crossD(a - c, p - c), n) >= -1.0e-9;
                        if (s0 && s1 && s2)
                            return true;
                    }
                }
            }
            return false;
        }
        for (int i = simplexSize; i > 0; --i)
            simplex[i] = simplex[i - 1];
        simplex[0] = next;
        ++simplexSize;
        if (gjkUpdateSimplex(simplex, simplexSize, dir))
            return true;
    }
    return false;
}

template <typename SupportA, typename SupportB>
static bool epaFromSimplex(const SupportA& supA, const SupportB& supB, MinkowskiSupport simplex[4],
                           int simplexSize, Vec3& outNormal, dFloat& outPenetration,
                           Vec3& outPoint) {
    // Expand degenerate (<4 vertex) simplices to a 4-vertex tetrahedron.
    static const Vec3d kAxes[6] = {{1, 0, 0},  {-1, 0, 0}, {0, 1, 0},
                                   {0, -1, 0}, {0, 0, 1},  {0, 0, -1}};
    if (simplexSize == 1) {
        for (const Vec3d& ax : kAxes) {
            const MinkowskiSupport v = makeMinkowskiSupport(supA, supB, ax);
            if (length2D(v.p - simplex[0].p) > 1.0e-10) {
                simplex[1] = v;
                simplexSize = 2;
                break;
            }
        }
    }
    if (simplexSize == 2) {
        const Vec3d ab = simplex[1].p - simplex[0].p;
        const Vec3d perp = anyPerpendicularD(ab);
        const Vec3d perp2 = normalizedD(crossD(ab, perp));
        const Vec3d dirs[4] = {perp, -perp, perp2, -perp2};
        for (const Vec3d& d : dirs) {
            const MinkowskiSupport v = makeMinkowskiSupport(supA, supB, d);
            if (length2D(crossD(ab, v.p - simplex[0].p)) > 1.0e-12) {
                simplex[2] = v;
                simplexSize = 3;
                break;
            }
        }
    }
    if (simplexSize == 3) {
        const Vec3d n = crossD(simplex[1].p - simplex[0].p, simplex[2].p - simplex[0].p);
        const Vec3d dirs[2] = {n, -n};
        for (const Vec3d& d : dirs) {
            if (length2D(d) <= 1.0e-12)
                continue;
            const MinkowskiSupport v = makeMinkowskiSupport(supA, supB, d);
            if (std::abs(dotD(v.p - simplex[0].p, normalizedD(d))) > 1.0e-8) {
                simplex[3] = v;
                simplexSize = 4;
                break;
            }
        }
    }
    if (simplexSize < 4)
        return false;

    // Ensure positive tetrahedron orientation around its centroid.
    const Vec3d centroid = (simplex[0].p + simplex[1].p + simplex[2].p + simplex[3].p) * 0.25;
    std::vector<MinkowskiSupport> verts;
    verts.reserve(64);
    for (int i = 0; i < 4; ++i)
        verts.push_back(simplex[i]);

    struct EpaFace {
        int i0, i1, i2;
        Vec3d normal;
        double dist;
    };
    auto makeFace = [&](int i0, int i1, int i2, EpaFace& f) -> bool {
        Vec3d n =
            crossD(verts[static_cast<std::size_t>(i1)].p - verts[static_cast<std::size_t>(i0)].p,
                   verts[static_cast<std::size_t>(i2)].p - verts[static_cast<std::size_t>(i0)].p);
        const double len = lengthD(n);
        if (len <= 1.0e-12)
            return false;
        n = n * (1.0 / len);
        double d = dotD(n, verts[static_cast<std::size_t>(i0)].p);
        if (d < 0.0) {
            std::swap(i1, i2);
            n = -n;
            d = -d;
        }
        f = {i0, i1, i2, n, d};
        return true;
    };

    std::vector<EpaFace> faces;
    faces.reserve(96);
    const int initTris[4][3] = {{0, 1, 2}, {0, 3, 1}, {0, 2, 3}, {1, 3, 2}};
    for (const auto& t : initTris) {
        int i0 = t[0], i1 = t[1], i2 = t[2];
        Vec3d n =
            crossD(verts[static_cast<std::size_t>(i1)].p - verts[static_cast<std::size_t>(i0)].p,
                   verts[static_cast<std::size_t>(i2)].p - verts[static_cast<std::size_t>(i0)].p);
        if (dotD(n, verts[static_cast<std::size_t>(i0)].p - centroid) < 0.0)
            std::swap(i1, i2);
        EpaFace f;
        if (makeFace(i0, i1, i2, f))
            faces.push_back(f);
    }
    if (faces.size() < 4)
        return false;

    std::size_t bestIdx = 0;
    for (int iter = 0; iter < 48; ++iter) {
        bestIdx = 0;
        for (std::size_t i = 1; i < faces.size(); ++i) {
            if (faces[i].dist < faces[bestIdx].dist)
                bestIdx = i;
        }
        const EpaFace best = faces[bestIdx];
        const MinkowskiSupport next = makeMinkowskiSupport(supA, supB, best.normal);
        const double nextDist = dotD(next.p, best.normal);
        if (nextDist - best.dist <= 1.0e-5)
            break;

        // Collect horizon edges of all faces visible from `next`.
        std::vector<std::pair<int, int>> horizon;
        std::vector<EpaFace> remaining;
        remaining.reserve(faces.size());
        for (const EpaFace& f : faces) {
            const Vec3d& v0 = verts[static_cast<std::size_t>(f.i0)].p;
            if (dotD(f.normal, next.p - v0) > 1.0e-8) {
                const std::pair<int, int> edges[3] = {{f.i0, f.i1}, {f.i1, f.i2}, {f.i2, f.i0}};
                for (const auto& e : edges) {
                    auto rev = std::find(horizon.begin(), horizon.end(),
                                         std::make_pair(e.second, e.first));
                    if (rev != horizon.end())
                        horizon.erase(rev);
                    else
                        horizon.push_back(e);
                }
            } else {
                remaining.push_back(f);
            }
        }
        if (horizon.empty())
            break;
        const int newIdx = static_cast<int>(verts.size());
        verts.push_back(next);
        faces.swap(remaining);
        for (const auto& e : horizon) {
            EpaFace nf;
            if (makeFace(e.first, e.second, newIdx, nf))
                faces.push_back(nf);
        }
        if (faces.empty())
            return false;
    }

    bestIdx = 0;
    for (std::size_t i = 1; i < faces.size(); ++i) {
        if (faces[i].dist < faces[bestIdx].dist)
            bestIdx = i;
    }
    const EpaFace& best = faces[bestIdx];
    if (best.dist <= 1.0e-7)
        return false;

    // Barycentric interpolation of witness points on the closest EPA face.
    const MinkowskiSupport& v0 = verts[static_cast<std::size_t>(best.i0)];
    const MinkowskiSupport& v1 = verts[static_cast<std::size_t>(best.i1)];
    const MinkowskiSupport& v2 = verts[static_cast<std::size_t>(best.i2)];
    const Vec3d proj = best.normal * best.dist;
    const Vec3d e0 = v1.p - v0.p, e1 = v2.p - v0.p, ep = proj - v0.p;
    const double d00 = dotD(e0, e0), d01 = dotD(e0, e1), d11 = dotD(e1, e1);
    const double d20 = dotD(ep, e0), d21 = dotD(ep, e1);
    const double denom = d00 * d11 - d01 * d01;
    double w1 = 1.0 / 3.0, w2 = 1.0 / 3.0;
    if (std::abs(denom) > 1.0e-12) {
        w1 = (d11 * d20 - d01 * d21) / denom;
        w2 = (d00 * d21 - d01 * d20) / denom;
    }
    w1 = std::max(0.0, std::min(1.0, w1));
    w2 = std::max(0.0, std::min(1.0 - w1, w2));
    const double w0 = 1.0 - w1 - w2;
    const Vec3d ptA = v0.a * w0 + v1.a * w1 + v2.a * w2;
    const Vec3d ptB = v0.b * w0 + v1.b * w1 + v2.b * w2;

    outNormal = best.normal.toVec3();
    outPenetration = static_cast<dFloat>(best.dist);
    outPoint = ((ptA + ptB) * 0.5).toVec3();
    return true;
}

static bool collideConvexGjkEpa(const CollisionImpl* a, const Matrix& ma, const CollisionImpl* b,
                                const Matrix& mb, CollisionResult& out) {
    const auto supA = [a, &ma](const Vec3d& d) {
        return supportPointPrimitiveD(a, ma, d);
    };
    const auto supB = [b, &mb](const Vec3d& d) {
        return supportPointPrimitiveD(b, mb, d);
    };
    MinkowskiSupport simplex[4];
    int simplexSize = 0;
    const Vec3d initDir(shapeCenter(b, mb) - shapeCenter(a, ma));
    if (!gjkIntersect(supA, supB, initDir, simplex, simplexSize))
        return false;
    Vec3 normal{};
    dFloat pen = 0;
    Vec3 point{};
    if (!epaFromSimplex(supA, supB, simplex, simplexSize, normal, pen, point))
        return false;
    out.normal = normalized(normal);
    out.penetration = pen;
    out.point = point;
    out.attribute = 0;
    return out.penetration > 0;
}

// Sutherland-Hodgman clipping of a 3D polygon or segment against a half-space:
// keeps points where dot(p - planePoint, inwardNormal) >= -tolerance.
static void clipPolygonByPlane(std::vector<Vec3>& poly, const Vec3& planePoint,
                               const Vec3& inwardNormal,
                               dFloat tolerance = static_cast<dFloat>(1.0e-4)) {
    if (poly.empty())
        return;
    if (poly.size() == 1) {
        if (dot(poly[0] - planePoint, inwardNormal) < -tolerance)
            poly.clear();
        return;
    }
    if (poly.size() == 2) {
        const Vec3 p0 = poly[0], p1 = poly[1];
        const dFloat d0 = dot(p0 - planePoint, inwardNormal);
        const dFloat d1 = dot(p1 - planePoint, inwardNormal);
        if (d0 < -tolerance && d1 < -tolerance) {
            poly.clear();
            return;
        }
        if (d0 >= -tolerance && d1 >= -tolerance)
            return;
        const dFloat denom = d0 - d1;
        const dFloat t = std::abs(denom) > kEpsilon
                             ? std::max<dFloat>(0, std::min<dFloat>(1, d0 / denom))
                             : static_cast<dFloat>(0.5);
        const Vec3 mid = p0 + (p1 - p0) * t;
        if (d0 < -tolerance)
            poly[0] = mid;
        else
            poly[1] = mid;
        return;
    }
    std::vector<Vec3> out;
    out.reserve(poly.size() + 2);
    const std::size_t count = poly.size();
    for (std::size_t i = 0; i < count; ++i) {
        const Vec3& curr = poly[i];
        const Vec3& next = poly[(i + 1) % count];
        const dFloat dc = dot(curr - planePoint, inwardNormal);
        const dFloat dn = dot(next - planePoint, inwardNormal);
        const bool inCurr = dc >= -tolerance;
        const bool inNext = dn >= -tolerance;
        if (inCurr)
            out.push_back(curr);
        if (inCurr != inNext) {
            const dFloat denom = dc - dn;
            if (std::abs(denom) > kEpsilon) {
                const dFloat t = std::max<dFloat>(0, std::min<dFloat>(1, dc / denom));
                out.push_back(curr + (next - curr) * t);
            }
        }
    }
    poly.swap(out);
}

struct SupportFeature {
    std::vector<Vec3>
        verts;  // 1 = point, 2 = segment, >=3 = CCW polygon viewed from outward `faceNormal`
    Vec3 faceNormal{0, 1, 0};
};

static SupportFeature getPrimitiveSupportFeature(const CollisionImpl* c, const Matrix& m,
                                                 const Vec3& dir) {
    SupportFeature feat;
    if (!c)
        return feat;
    const Vec3 d = normalized(dir);
    const Vec3 center = shapeCenter(c, m);
    const Vec3 ax = normalized(matrixAxis(m, 0), Vec3{1, 0, 0});
    const Vec3 ay = normalized(matrixAxis(m, 1), Vec3{0, 1, 0});
    const Vec3 az = normalized(matrixAxis(m, 2), Vec3{0, 0, 1});
    if (c->type == ShapeType::Box) {
        const Vec3 axes[3] = {ax, ay, az};
        const Vec3 ext = halfExtents(c);
        const dFloat e[3] = {ext.x, ext.y, ext.z};
        int bestAxis = 0;
        dFloat bestAbs = -1;
        dFloat bestSign = 1;
        for (int i = 0; i < 3; ++i) {
            const dFloat proj = dot(d, axes[i]);
            if (std::abs(proj) > bestAbs) {
                bestAbs = std::abs(proj);
                bestAxis = i;
                bestSign = proj >= 0 ? static_cast<dFloat>(1) : static_cast<dFloat>(-1);
            }
        }
        const int uIdx = (bestAxis + 1) % 3;
        const int vIdx = (bestAxis + 2) % 3;
        const Vec3 fn = axes[bestAxis] * bestSign;
        Vec3 u = axes[uIdx] * e[uIdx];
        Vec3 v = axes[vIdx] * e[vIdx];
        if (dot(cross(u, v), fn) < 0)
            v = v * -1.0f;
        const Vec3 fc = center + fn * e[bestAxis];
        feat.faceNormal = fn;
        feat.verts = {fc - u - v, fc + u - v, fc + u + v, fc - u + v};
        return feat;
    }
    if (c->type == ShapeType::Cylinder) {
        const dFloat r = std::abs(c->size.x);
        const dFloat h = std::abs(c->size.y) * static_cast<dFloat>(0.5);
        const dFloat axial = dot(d, ax);
        if (std::abs(axial) > static_cast<dFloat>(0.707)) {
            const dFloat capSign = axial >= 0 ? static_cast<dFloat>(1) : static_cast<dFloat>(-1);
            const Vec3 fn = ax * capSign;
            const Vec3 capCenter = center + fn * h;
            Vec3 u = ay, v = az;
            if (dot(cross(u, v), fn) < 0)
                v = v * -1.0f;
            feat.faceNormal = fn;
            feat.verts.reserve(8);
            for (int k = 0; k < 8; ++k) {
                const dFloat ang = static_cast<dFloat>(k) * (kPi * static_cast<dFloat>(0.25));
                feat.verts.push_back(capCenter + (u * std::cos(ang) + v * std::sin(ang)) * r);
            }
            return feat;
        }
        // Cylinder side contact: 2-vertex generator segment along axial direction.
        const Vec3 radial = normalized(d - ax * axial, ay);
        feat.faceNormal = radial;
        feat.verts = {center - ax * h + radial * r, center + ax * h + radial * r};
        return feat;
    }
    if (c->type == ShapeType::Capsule) {
        const dFloat r = std::abs(c->size.x);
        const dFloat halfSeg =
            std::max<dFloat>(0, std::abs(c->size.y) * static_cast<dFloat>(0.5) - r);
        const dFloat axial = dot(d, ax);
        if (halfSeg > kEpsilon && std::abs(axial) < static_cast<dFloat>(0.25)) {
            const Vec3 radial = normalized(d - ax * axial, ay);
            feat.faceNormal = radial;
            feat.verts = {center - ax * halfSeg + radial * r, center + ax * halfSeg + radial * r};
            return feat;
        }
        feat.faceNormal = d;
        feat.verts = {supportPoint(c, m, d)};
        return feat;
    }
    feat.faceNormal = d;
    feat.verts = {supportPoint(c, m, d)};
    return feat;
}

static Vec3 closestPointOnSegment(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 ab = b - a;
    const dFloat denom = length2(ab);
    const dFloat t =
        denom > kEpsilon ? std::max<dFloat>(0, std::min<dFloat>(1, dot(p - a, ab) / denom)) : 0;
    return a + ab * t;
}

static void closestPointsOnSegments(const Vec3& p1, const Vec3& q1, const Vec3& p2, const Vec3& q2,
                                    Vec3& c1, Vec3& c2) {
    const Vec3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    const dFloat a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
    dFloat s = 0, t = 0;
    if (a <= kEpsilon && e <= kEpsilon) {
        c1 = p1;
        c2 = p2;
        return;
    }
    if (a <= kEpsilon)
        t = std::max<dFloat>(0, std::min<dFloat>(1, f / e));
    else {
        const dFloat c = dot(d1, r);
        if (e <= kEpsilon)
            s = std::max<dFloat>(0, std::min<dFloat>(1, -c / a));
        else {
            const dFloat b = dot(d1, d2), denom = a * e - b * b;
            if (std::abs(denom) > kEpsilon)
                s = std::max<dFloat>(0, std::min<dFloat>(1, (b * f - c * e) / denom));
            t = (b * s + f) / e;
            if (t < 0) {
                t = 0;
                s = std::max<dFloat>(0, std::min<dFloat>(1, -c / a));
            } else if (t > 1) {
                t = 1;
                s = std::max<dFloat>(0, std::min<dFloat>(1, (b - c) / a));
            }
        }
    }
    c1 = p1 + d1 * s;
    c2 = p2 + d2 * t;
}

static void buildClippedManifold(const CollisionImpl* a, const Matrix& ma, const CollisionImpl* b,
                                 const Matrix& mb, const CollisionResult& base,
                                 std::vector<CollisionResult>& contacts, std::size_t limit) {
    const Vec3 n = normalized(base.normal);  // A -> B
    const SupportFeature featA = getPrimitiveSupportFeature(a, ma, n);
    const SupportFeature featB = getPrimitiveSupportFeature(b, mb, n * -1.0f);
    if (featA.verts.size() <= 1 || featB.verts.size() <= 1) {
        appendContactUnique(contacts, base, limit);
        return;
    }
    // Segment vs Segment (e.g., cylinder side vs capsule side).
    if (featA.verts.size() == 2 && featB.verts.size() == 2) {
        const Vec3 dA = featA.verts[1] - featA.verts[0];
        const Vec3 dB = featB.verts[1] - featB.verts[0];
        const dFloat lenA = length(dA), lenB = length(dB);
        if (lenA > kEpsilon && lenB > kEpsilon &&
            std::abs(dot(dA / lenA, dB / lenB)) > static_cast<dFloat>(0.95)) {
            const Vec3 u = dA / lenA;
            dFloat t0 = dot(featB.verts[0] - featA.verts[0], u);
            dFloat t1 = dot(featB.verts[1] - featA.verts[0], u);
            if (t0 > t1)
                std::swap(t0, t1);
            const dFloat lo = std::max<dFloat>(0, t0), hi = std::min<dFloat>(lenA, t1);
            if (hi >= lo - kEpsilon) {
                const dFloat ts[2] = {lo, hi};
                const int cnt = (hi - lo > static_cast<dFloat>(1.0e-3)) ? 2 : 1;
                for (int i = 0; i < cnt; ++i) {
                    const Vec3 pA = featA.verts[0] + u * ts[i];
                    const Vec3 pB = closestPointOnSegment(pA, featB.verts[0], featB.verts[1]);
                    CollisionResult c = base;
                    c.point = (pA + pB) * static_cast<dFloat>(0.5);
                    appendContactUnique(contacts, c, limit);
                }
                return;
            }
        }
        Vec3 cA, cB;
        closestPointsOnSegments(featA.verts[0], featA.verts[1], featB.verts[0], featB.verts[1], cA,
                                cB);
        CollisionResult c = base;
        c.point = (cA + cB) * static_cast<dFloat>(0.5);
        appendContactUnique(contacts, c, limit);
        return;
    }

    // Polygon vs Polygon or Polygon vs Segment: pick the polygon whose face normal
    // is better aligned with `n` as reference, clip incident against its edges.
    bool refIsA = true;
    if (featA.verts.size() < 3)
        refIsA = false;
    else if (featB.verts.size() >= 3) {
        const dFloat alignA = std::abs(dot(featA.faceNormal, n));
        const dFloat alignB = std::abs(dot(featB.faceNormal, n));
        refIsA = (alignA + static_cast<dFloat>(1.0e-3)) >= alignB;
    }
    const SupportFeature& ref = refIsA ? featA : featB;
    const SupportFeature& inc = refIsA ? featB : featA;

    std::vector<Vec3> clipped = inc.verts;
    const std::size_t refCount = ref.verts.size();
    for (std::size_t i = 0; i < refCount && !clipped.empty(); ++i) {
        const Vec3& e0 = ref.verts[i];
        const Vec3& e1 = ref.verts[(i + 1) % refCount];
        const Vec3 inward = normalized(cross(ref.faceNormal, e1 - e0));
        clipPolygonByPlane(clipped, e0, inward, static_cast<dFloat>(2.0e-4));
    }

    const Vec3 refOrigin = ref.verts[0];
    const Vec3 refOut = ref.faceNormal;
    const std::size_t beforeCount = contacts.size();
    for (const Vec3& v : clipped) {
        // Incident vertex penetrates into reference when behind ref's outward face plane.
        const dFloat depth = dot(refOrigin - v, refOut);
        if (depth <= static_cast<dFloat>(-1.0e-4))
            continue;
        const dFloat clampedDepth = std::max<dFloat>(static_cast<dFloat>(1.0e-5), depth);
        CollisionResult c = base;
        c.penetration = clampedDepth;
        // Midpoint between incident vertex and its projection onto the reference face.
        c.point = v + refOut * (clampedDepth * static_cast<dFloat>(0.5));
        appendContactUnique(contacts, c, limit);
    }
    if (contacts.size() == beforeCount)
        appendContactUnique(contacts, base, limit);
}

static bool collideBoxBoxDetailed(const CollisionImpl* a, const Matrix& ma, const CollisionImpl* b,
                                  const Matrix& mb, CollisionResult& out, int& outBestAxisIndex) {
    const Vec3 ea = halfExtents(a), eb = halfExtents(b);
    const Vec3 ca = shapeCenter(a, ma), cb = shapeCenter(b, mb);
    const Vec3 aAxis[3] = {normalized(matrixAxis(ma, 0)), normalized(matrixAxis(ma, 1)),
                           normalized(matrixAxis(ma, 2))};
    const Vec3 bAxis[3] = {normalized(matrixAxis(mb, 0)), normalized(matrixAxis(mb, 1)),
                           normalized(matrixAxis(mb, 2))};
    const Vec3 delta = cb - ca;
    const Vec3 candidates[15] = {aAxis[0],
                                 aAxis[1],
                                 aAxis[2],
                                 bAxis[0],
                                 bAxis[1],
                                 bAxis[2],
                                 cross(aAxis[0], bAxis[0]),
                                 cross(aAxis[0], bAxis[1]),
                                 cross(aAxis[0], bAxis[2]),
                                 cross(aAxis[1], bAxis[0]),
                                 cross(aAxis[1], bAxis[1]),
                                 cross(aAxis[1], bAxis[2]),
                                 cross(aAxis[2], bAxis[0]),
                                 cross(aAxis[2], bAxis[1]),
                                 cross(aAxis[2], bAxis[2])};
    dFloat minOverlap = std::numeric_limits<dFloat>::max();
    dFloat bestScore = std::numeric_limits<dFloat>::max();
    Vec3 bestAxis{0, 1, 0};
    int bestIndex = -1;
    for (int idx = 0; idx < 15; ++idx) {
        const Vec3& raw = candidates[idx];
        const dFloat axisLen2 = length2(raw);
        if (axisLen2 < static_cast<dFloat>(1.0e-8))
            continue;
        const Vec3 axis = raw / std::sqrt(axisLen2);
        const dFloat ra = std::abs(dot(axis, aAxis[0])) * ea.x +
                          std::abs(dot(axis, aAxis[1])) * ea.y +
                          std::abs(dot(axis, aAxis[2])) * ea.z;
        const dFloat rb = std::abs(dot(axis, bAxis[0])) * eb.x +
                          std::abs(dot(axis, bAxis[1])) * eb.y +
                          std::abs(dot(axis, bAxis[2])) * eb.z;
        const dFloat centerDistance = dot(delta, axis);
        const dFloat overlap = ra + rb - std::abs(centerDistance);
        if (overlap <= 0)
            return false;
        // Prefer face axes over nearly-tied edge-edge cross products to avoid
        // noisy normals on resting face contacts.
        const dFloat score =
            idx >= 6 ? overlap * static_cast<dFloat>(1.02) + static_cast<dFloat>(1.0e-4) : overlap;
        if (score < bestScore) {
            bestScore = score;
            minOverlap = overlap;
            bestIndex = idx;
            bestAxis = centerDistance >= 0 ? axis : axis * -1.0f;
        }
    }
    if (bestIndex < 0)
        return false;
    outBestAxisIndex = bestIndex;
    out.normal = bestAxis;
    out.penetration = minOverlap;
    out.attribute = 0;
    if (bestIndex >= 6) {
        const int ia = (bestIndex - 6) / 3;
        const int ib = (bestIndex - 6) % 3;
        const dFloat eA[3] = {ea.x, ea.y, ea.z};
        const dFloat eB[3] = {eb.x, eb.y, eb.z};
        Vec3 edgeCenterA = ca, edgeCenterB = cb;
        for (int k = 0; k < 3; ++k) {
            if (k != ia)
                edgeCenterA += aAxis[k] * (dot(bestAxis, aAxis[k]) >= 0 ? eA[k] : -eA[k]);
            if (k != ib)
                edgeCenterB += bAxis[k] * (dot(bestAxis, bAxis[k]) >= 0 ? -eB[k] : eB[k]);
        }
        Vec3 cA, cB;
        closestPointsOnSegments(edgeCenterA - aAxis[ia] * eA[ia], edgeCenterA + aAxis[ia] * eA[ia],
                                edgeCenterB - bAxis[ib] * eB[ib], edgeCenterB + bAxis[ib] * eB[ib],
                                cA, cB);
        out.point = (cA + cB) * static_cast<dFloat>(0.5);
    } else {
        const Vec3 pa = supportPoint(a, ma, bestAxis);
        const Vec3 pb = supportPoint(b, mb, bestAxis * -1.0f);
        out.point = (pa + pb) * static_cast<dFloat>(0.5);
    }
    return true;
}

static bool collideBoxBox(const CollisionImpl* a, const Matrix& ma, const CollisionImpl* b,
                          const Matrix& mb, CollisionResult& out) {
    int bestIndex = -1;
    return collideBoxBoxDetailed(a, ma, b, mb, out, bestIndex);
}

static void collectBoxBoxContacts(const CollisionImpl* a, const Matrix& ma, const CollisionImpl* b,
                                  const Matrix& mb, std::vector<CollisionResult>& contacts,
                                  std::size_t limit) {
    CollisionResult base;
    int bestIndex = -1;
    if (!collideBoxBoxDetailed(a, ma, b, mb, base, bestIndex))
        return;
    if (bestIndex >= 6) {
        appendContactUnique(contacts, base, limit);
        return;
    }
    buildClippedManifold(a, ma, b, mb, base, contacts, limit);
}

static bool collideSphereBox(const CollisionImpl* sphere, const Matrix& sm,
                             const CollisionImpl* box, const Matrix& bm, CollisionResult& out,
                             bool sphereIsA) {
    dFloat radius = 0;
    if (!uniformSphere(sphere, &radius))
        return false;
    const Vec3 localCenter = inverseTransformPoint(bm, shapeCenter(sphere, sm));
    const Vec3 e = halfExtents(box);
    Vec3 closest = clampVec(localCenter, e * -1.0f, e);
    Vec3 localDelta = localCenter - closest;
    dFloat distance = length(localDelta);
    Vec3 boxToSphereLocal{};
    dFloat penetration = 0;
    if (distance > kEpsilon) {
        if (distance >= radius)
            return false;
        boxToSphereLocal = localDelta / distance;
        penetration = radius - distance;
    } else {
        const dFloat gaps[3] = {e.x - std::abs(localCenter.x), e.y - std::abs(localCenter.y),
                                e.z - std::abs(localCenter.z)};
        int axis = gaps[0] <= gaps[1] && gaps[0] <= gaps[2] ? 0 : (gaps[1] <= gaps[2] ? 1 : 2);
        const dFloat sign = (axis == 0   ? localCenter.x
                             : axis == 1 ? localCenter.y
                                         : localCenter.z) >= 0
                                ? 1.0f
                                : -1.0f;
        if (axis == 0) {
            closest.x = sign * e.x;
            boxToSphereLocal = {sign, 0, 0};
        } else if (axis == 1) {
            closest.y = sign * e.y;
            boxToSphereLocal = {0, sign, 0};
        } else {
            closest.z = sign * e.z;
            boxToSphereLocal = {0, 0, sign};
        }
        penetration = radius + std::max<dFloat>(0, gaps[axis]);
    }
    const Vec3 boxToSphere = normalized(transformDirection(bm, boxToSphereLocal));
    out.normal = sphereIsA ? boxToSphere * -1.0f : boxToSphere;
    out.penetration = penetration;
    out.point = transformPoint(bm, closest);
    out.attribute = 0;
    return true;
}

static bool collideCylinderSphere(const CollisionImpl* cylinder, const Matrix& cm,
                                  const CollisionImpl* sphere, const Matrix& sm,
                                  CollisionResult& out, bool cylinderIsA) {
    dFloat sphereRadius = 0;
    if (!uniformSphere(sphere, &sphereRadius))
        return false;
    const dFloat cylR = std::abs(cylinder->size.x);
    const dFloat cylH = std::abs(cylinder->size.y) * static_cast<dFloat>(0.5);
    const Vec3 localCenter = inverseTransformPoint(cm, shapeCenter(sphere, sm));
    const dFloat clampedX = std::max(-cylH, std::min(cylH, localCenter.x));
    const dFloat radialDist =
        std::sqrt(localCenter.y * localCenter.y + localCenter.z * localCenter.z);
    Vec3 closestLocal{clampedX, localCenter.y, localCenter.z};
    if (radialDist > cylR && radialDist > kEpsilon) {
        const dFloat scale = cylR / radialDist;
        closestLocal.y *= scale;
        closestLocal.z *= scale;
    }
    const Vec3 localDelta = localCenter - closestLocal;
    const dFloat dist = length(localDelta);
    Vec3 cylToSphereLocal{};
    dFloat penetration = 0;
    if (dist > kEpsilon) {
        if (dist >= sphereRadius)
            return false;
        cylToSphereLocal = localDelta / dist;
        penetration = sphereRadius - dist;
    } else {
        const dFloat capGap = cylH - std::abs(localCenter.x);
        const dFloat sideGap = cylR - radialDist;
        if (capGap <= sideGap) {
            const dFloat signX =
                localCenter.x >= 0 ? static_cast<dFloat>(1) : static_cast<dFloat>(-1);
            closestLocal.x = signX * cylH;
            cylToSphereLocal = {signX, 0, 0};
            penetration = sphereRadius + std::max<dFloat>(0, capGap);
        } else {
            const Vec3 radDir = radialDist > kEpsilon ? Vec3{0, localCenter.y / radialDist,
                                                             localCenter.z / radialDist}
                                                      : Vec3{0, 1, 0};
            closestLocal.y = radDir.y * cylR;
            closestLocal.z = radDir.z * cylR;
            cylToSphereLocal = radDir;
            penetration = sphereRadius + std::max<dFloat>(0, sideGap);
        }
    }
    const Vec3 cylToSphere = normalized(transformDirection(cm, cylToSphereLocal));
    out.normal = cylinderIsA ? cylToSphere : cylToSphere * -1.0f;
    out.penetration = penetration;
    const Vec3 onCyl = transformPoint(cm, closestLocal);
    const Vec3 onSph = shapeCenter(sphere, sm) - cylToSphere * sphereRadius;
    out.point = (onCyl + onSph) * static_cast<dFloat>(0.5);
    out.attribute = 0;
    return true;
}

static bool collideCapsuleSphere(const CollisionImpl* capsule, const Matrix& cm,
                                 const CollisionImpl* sphere, const Matrix& sm,
                                 CollisionResult& out, bool capsuleIsA) {
    dFloat sphereRadius = 0;
    if (!uniformSphere(sphere, &sphereRadius))
        return false;
    const dFloat r = std::abs(capsule->size.x);
    const dFloat halfSegment = std::max<dFloat>(0, std::abs(capsule->size.y) * 0.5f - r);
    const Vec3 axis = normalized(matrixAxis(cm, 0));
    const Vec3 center = shapeCenter(capsule, cm);
    const Vec3 a = center - axis * halfSegment, b = center + axis * halfSegment;
    const Vec3 sphereCenter = shapeCenter(sphere, sm);
    const Vec3 onAxis = closestPointOnSegment(sphereCenter, a, b);
    Vec3 delta = sphereCenter - onAxis;
    const dFloat distance = length(delta);
    const dFloat penetration = r + sphereRadius - distance;
    if (penetration <= 0)
        return false;
    const Vec3 capsuleToSphere = distance > kEpsilon ? delta / distance : axis;
    out.normal = capsuleIsA ? capsuleToSphere : capsuleToSphere * -1.0f;
    out.penetration = penetration;
    const Vec3 onCapsule = onAxis + capsuleToSphere * r;
    const Vec3 onSphere = sphereCenter - capsuleToSphere * sphereRadius;
    out.point = (onCapsule + onSphere) * 0.5f;
    out.attribute = 0;
    return true;
}

static bool collideCapsuleCapsule(const CollisionImpl* a, const Matrix& ma, const CollisionImpl* b,
                                  const Matrix& mb, CollisionResult& out) {
    const dFloat ra = std::abs(a->size.x), rb = std::abs(b->size.x);
    const dFloat ha = std::max<dFloat>(0, std::abs(a->size.y) * 0.5f - ra);
    const dFloat hb = std::max<dFloat>(0, std::abs(b->size.y) * 0.5f - rb);
    const Vec3 ca = shapeCenter(a, ma), cb = shapeCenter(b, mb);
    const Vec3 aa = normalized(matrixAxis(ma, 0)), ab = normalized(matrixAxis(mb, 0));
    Vec3 p, q;
    closestPointsOnSegments(ca - aa * ha, ca + aa * ha, cb - ab * hb, cb + ab * hb, p, q);
    const Vec3 delta = q - p;
    const dFloat dist = length(delta), penetration = ra + rb - dist;
    if (penetration <= 0)
        return false;
    const Vec3 n = dist > kEpsilon ? delta / dist : normalized(cb - ca);
    out.normal = n;
    out.penetration = penetration;
    out.point = ((p + n * ra) + (q - n * rb)) * 0.5f;
    out.attribute = 0;
    return true;
}

static bool collidePrimitivePair(const CollisionImpl* a, const Matrix& ma, const CollisionImpl* b,
                                 const Matrix& mb, CollisionResult& out) {
    if (!a || !b || a->type == ShapeType::Null || b->type == ShapeType::Null ||
        a->type == ShapeType::Tree || b->type == ShapeType::Tree)
        return false;
    if (a->type == ShapeType::Box && b->type == ShapeType::Box)
        return collideBoxBox(a, ma, b, mb, out);
    dFloat radiusA = 0, radiusB = 0;
    if (uniformSphere(a, &radiusA) && uniformSphere(b, &radiusB)) {
        const Vec3 ca = shapeCenter(a, ma), cb = shapeCenter(b, mb), delta = cb - ca;
        const dFloat dist = length(delta), penetration = radiusA + radiusB - dist;
        if (penetration <= 0)
            return false;
        const Vec3 n = dist > kEpsilon ? delta / dist : Vec3{0, 1, 0};
        out.normal = n;
        out.penetration = penetration;
        out.point = (ca + n * radiusA + cb - n * radiusB) * 0.5f;
        out.attribute = 0;
        return true;
    }
    if (a->type == ShapeType::Sphere && b->type == ShapeType::Box && uniformSphere(a, &radiusA))
        return collideSphereBox(a, ma, b, mb, out, true);
    if (a->type == ShapeType::Box && b->type == ShapeType::Sphere && uniformSphere(b, &radiusB))
        return collideSphereBox(b, mb, a, ma, out, false);
    if (a->type == ShapeType::Cylinder && b->type == ShapeType::Sphere &&
        uniformSphere(b, &radiusB))
        return collideCylinderSphere(a, ma, b, mb, out, true);
    if (a->type == ShapeType::Sphere && b->type == ShapeType::Cylinder &&
        uniformSphere(a, &radiusA))
        return collideCylinderSphere(b, mb, a, ma, out, false);
    if (a->type == ShapeType::Capsule && b->type == ShapeType::Sphere && uniformSphere(b, &radiusB))
        return collideCapsuleSphere(a, ma, b, mb, out, true);
    if (a->type == ShapeType::Sphere && b->type == ShapeType::Capsule && uniformSphere(a, &radiusA))
        return collideCapsuleSphere(b, mb, a, ma, out, false);
    if (a->type == ShapeType::Capsule && b->type == ShapeType::Capsule)
        return collideCapsuleCapsule(a, ma, b, mb, out);

    // Exact Minkowski GJK+EPA for all remaining convex combinations:
    // Cylinder-Box, Capsule-Box, Cylinder-Cylinder, Cylinder-Capsule, Ellipsoid-*.
    return collideConvexGjkEpa(a, ma, b, mb, out);
}

static bool collidePrimitiveSingleTriangle(const CollisionImpl* primitive, const Matrix& pm,
                                           const Vec3& a, const Vec3& b, const Vec3& c,
                                           int attribute, bool treeIsA,
                                           std::vector<CollisionResult>& contacts,
                                           std::size_t limit) {
    const Vec3 rawCross = cross(b - a, c - a);
    const dFloat area2 = length(rawCross);
    if (area2 <= static_cast<dFloat>(1.0e-10))
        return false;
    const Vec3 triN = rawCross / area2;
    const Vec3 center = shapeCenter(primitive, pm);

    // Tree collision faces are one-sided (front-face only): CCW cross(b - a, c - a)
    // points outward into playable space, so back-facing hits are rejected.
    const dFloat centerDist = dot(center - a, triN);
    if (centerDist <= 0)
        return false;

    const Vec3 deepest = supportPoint(primitive, pm, triN * -1.0f);
    const dFloat planeDepth = -dot(deepest - a, triN);
    if (planeDepth <= 0)
        return false;

    // Fast analytic path for uniform sphere vs one-sided triangle.
    dFloat sphereRadius = 0;
    if (uniformSphere(primitive, &sphereRadius)) {
        const Vec3 q = closestPointTriangle(center, a, b, c);
        const Vec3 delta = center - q;
        const dFloat dist2 = length2(delta);
        if (dist2 >= sphereRadius * sphereRadius)
            return false;
        const dFloat dist = std::sqrt(std::max<dFloat>(0, dist2));
        const Vec3 n = dist > kEpsilon ? (delta / dist) : triN;
        if (dot(n, triN) <= 0)
            return false;
        CollisionResult hit;
        hit.point = q;
        hit.normal = treeIsA ? n : n * -1.0f;
        hit.penetration = sphereRadius - dist;
        hit.attribute = attribute;
        appendContactUnique(contacts, hit, limit);
        return true;
    }

    // Exact 3D GJK overlap test against the finite triangle to avoid phantom
    // hits along edges, seams, and ledges.
    const Vec3d ta(a), tb(b), tc(c);
    const auto supP = [primitive, &pm](const Vec3d& d) {
        return supportPointPrimitiveD(primitive, pm, d);
    };
    const auto supTri = [&ta, &tb, &tc](const Vec3d& d) {
        const double da = dotD(ta, d), db = dotD(tb, d), dc = dotD(tc, d);
        return (da >= db && da >= dc) ? ta : (db >= dc ? tb : tc);
    };
    MinkowskiSupport simplex[4];
    int simplexSize = 0;
    const Vec3d triCenter = (ta + tb + tc) * (1.0 / 3.0);
    if (!gjkIntersect(supP, supTri, triCenter - Vec3d(center), simplex, simplexSize))
        return false;

    // Compute the true minimum translation vector via EPA first so shallow
    // side-grazing overlaps against a horizontal surface do not get resolved
    // along the vertical face normal and pop bodies onto ledges or tables.
    Vec3 epaNorm{};
    dFloat epaPen = 0;
    Vec3 epaPoint{};
    const bool hasEpa =
        epaFromSimplex(supP, supTri, simplex, simplexSize, epaNorm, epaPen, epaPoint);
    if (hasEpa) {
        // epaNorm points from primitive toward triangle; flip to triangle -> primitive.
        const Vec3 triToPrim = normalized(epaNorm * -1.0f);
        const dFloat alignTriN = dot(triToPrim, triN);
        // Ignore edge-on or back-facing separations; the adjacent face in the
        // mesh provides the proper lateral contact.
        if (alignTriN <= static_cast<dFloat>(1.0e-3))
            return false;

        const bool useFaceClip =
            alignTriN > static_cast<dFloat>(0.707) &&
            planeDepth <= epaPen * static_cast<dFloat>(1.15) + static_cast<dFloat>(2.0e-3);
        if (useFaceClip) {
            // Clip the primitive's opposing support feature against the triangle's
            // three edge planes to emit clean face-interior contacts along triN.
            const SupportFeature feat = getPrimitiveSupportFeature(primitive, pm, triN * -1.0f);
            std::vector<Vec3> clipped = feat.verts;
            const Vec3 e0In = normalized(cross(triN, b - a));
            const Vec3 e1In = normalized(cross(triN, c - b));
            const Vec3 e2In = normalized(cross(triN, a - c));
            clipPolygonByPlane(clipped, a, e0In, static_cast<dFloat>(2.0e-4));
            clipPolygonByPlane(clipped, b, e1In, static_cast<dFloat>(2.0e-4));
            clipPolygonByPlane(clipped, c, e2In, static_cast<dFloat>(2.0e-4));

            const std::size_t beforeCount = contacts.size();
            for (const Vec3& v : clipped) {
                const dFloat depth = -dot(v - a, triN);
                if (depth <= static_cast<dFloat>(1.0e-6))
                    continue;
                CollisionResult hit;
                hit.point = v + triN * depth;
                hit.normal = treeIsA ? triN : triN * -1.0f;
                hit.penetration = depth;
                hit.attribute = attribute;
                appendContactUnique(contacts, hit, limit);
            }
            if (contacts.size() > beforeCount)
                return true;
        }

        if (epaPen > 0) {
            CollisionResult hit;
            hit.point = closestPointTriangle(epaPoint, a, b, c);
            hit.normal = treeIsA ? triToPrim : triToPrim * -1.0f;
            hit.penetration = epaPen;
            hit.attribute = attribute;
            appendContactUnique(contacts, hit, limit);
            return true;
        }
        return false;
    }

    // Fallback for degenerate grazing simplices: only emit a face contact when
    // penetration is shallow and cleanly inside the triangle.
    const SupportFeature feat = getPrimitiveSupportFeature(primitive, pm, triN * -1.0f);
    std::vector<Vec3> clipped = feat.verts;
    const Vec3 e0In = normalized(cross(triN, b - a));
    const Vec3 e1In = normalized(cross(triN, c - b));
    const Vec3 e2In = normalized(cross(triN, a - c));
    clipPolygonByPlane(clipped, a, e0In, static_cast<dFloat>(2.0e-4));
    clipPolygonByPlane(clipped, b, e1In, static_cast<dFloat>(2.0e-4));
    clipPolygonByPlane(clipped, c, e2In, static_cast<dFloat>(2.0e-4));
    const std::size_t beforeCount = contacts.size();
    for (const Vec3& v : clipped) {
        const dFloat depth = -dot(v - a, triN);
        if (depth <= static_cast<dFloat>(1.0e-6) || depth > static_cast<dFloat>(0.10))
            continue;
        CollisionResult hit;
        hit.point = v + triN * depth;
        hit.normal = treeIsA ? triN : triN * -1.0f;
        hit.penetration = depth;
        hit.attribute = attribute;
        appendContactUnique(contacts, hit, limit);
    }
    return contacts.size() > beforeCount;
}

static void collectTreeContacts(const CollisionImpl* primitive, const Matrix& pm,
                                const CollisionImpl* tree, const Matrix& tm, bool treeIsA,
                                std::vector<CollisionResult>& contacts, std::size_t limit) {
    if (!primitive || !tree || tree->type != ShapeType::Tree ||
        primitive->type == ShapeType::Tree || primitive->type == ShapeType::Null)
        return;
    std::vector<std::size_t> candidateTriangles;
    queryTreeTriangles(tree, tm, primitive, pm, candidateTriangles);
    for (const std::size_t triangleIndex : candidateTriangles) {
        const auto& tri = tree->triangles[triangleIndex];
        const Vec3 a = transformPoint(tm, tri.a), b = transformPoint(tm, tri.b),
                   c = transformPoint(tm, tri.c);
        collidePrimitiveSingleTriangle(primitive, pm, a, b, c, tri.attribute, treeIsA, contacts,
                                       limit);
    }
}

static bool collidePrimitiveTree(const CollisionImpl* primitive, const Matrix& pm,
                                 const CollisionImpl* tree, const Matrix& tm,
                                 CollisionResult& out) {
    std::vector<CollisionResult> hits;
    collectTreeContacts(primitive, pm, tree, tm, true, hits, 8);
    if (hits.empty())
        return false;
    auto best = std::max_element(hits.begin(), hits.end(),
                                 [](const CollisionResult& x, const CollisionResult& y) {
                                     return x.penetration < y.penetration;
                                 });
    out = *best;
    return true;
}

static bool collideShapes(const CollisionImpl* a, const Matrix& ma, const CollisionImpl* b,
                          const Matrix& mb, CollisionResult& out) {
    if (!a || !b)
        return false;
    if (a->type == ShapeType::Compound) {
        for (auto* child : a->children) {
            CollisionResult r;
            if (collideShapes(child, multiply(ma, child->offset), b, mb, r) &&
                r.penetration > out.penetration)
                out = r;
        }
        return out.penetration > 0;
    }
    if (b->type == ShapeType::Compound) {
        for (auto* child : b->children) {
            CollisionResult r;
            if (collideShapes(a, ma, child, multiply(mb, child->offset), r) &&
                r.penetration > out.penetration)
                out = r;
        }
        return out.penetration > 0;
    }
    if (a->type == ShapeType::Tree)
        return collidePrimitiveTree(b, mb, a, ma, out);
    if (b->type == ShapeType::Tree)
        return collidePrimitiveTree(a, ma, b, mb, out) ? (out.normal = out.normal * -1.0f, true)
                                                       : false;
    return collidePrimitivePair(a, ma, b, mb, out);
}

static void appendContactUnique(std::vector<CollisionResult>& contacts,
                                const CollisionResult& candidate, std::size_t limit) {
    if (candidate.penetration <= 0 || limit == 0)
        return;
    for (auto& existing : contacts) {
        if (length2(existing.point - candidate.point) < static_cast<dFloat>(1.0e-6) &&
            dot(normalized(existing.normal), normalized(candidate.normal)) >
                static_cast<dFloat>(0.95)) {
            if (candidate.penetration > existing.penetration)
                existing = candidate;
            return;
        }
    }
    contacts.push_back(candidate);
    if (contacts.size() > limit) {
        auto worst = std::min_element(contacts.begin(), contacts.end(),
                                      [](const CollisionResult& a, const CollisionResult& b) {
                                          return a.penetration < b.penetration;
                                      });
        contacts.erase(worst);
    }
}

static void collectCollisionContacts(const CollisionImpl* a, const Matrix& ma,
                                     const CollisionImpl* b, const Matrix& mb,
                                     std::vector<CollisionResult>& contacts, std::size_t limit) {
    if (!a || !b || contacts.size() >= limit)
        return;
    if (a->type == ShapeType::Compound) {
        for (auto* child : a->children) {
            collectCollisionContacts(child, multiply(ma, child->offset), b, mb, contacts, limit);
            if (contacts.size() >= limit)
                break;
        }
        return;
    }
    if (b->type == ShapeType::Compound) {
        for (auto* child : b->children) {
            collectCollisionContacts(a, ma, child, multiply(mb, child->offset), contacts, limit);
            if (contacts.size() >= limit)
                break;
        }
        return;
    }
    if (a->type == ShapeType::Tree && b->type != ShapeType::Tree) {
        collectTreeContacts(b, mb, a, ma, true, contacts, limit);
        return;
    }
    if (b->type == ShapeType::Tree && a->type != ShapeType::Tree) {
        collectTreeContacts(a, ma, b, mb, false, contacts, limit);
        return;
    }
    if (a->type == ShapeType::Box && b->type == ShapeType::Box) {
        collectBoxBoxContacts(a, ma, b, mb, contacts, limit);
        return;
    }
    CollisionResult result;
    if (!collidePrimitivePair(a, ma, b, mb, result))
        return;
    const bool needsManifold = (a->type == ShapeType::Box || a->type == ShapeType::Cylinder ||
                                a->type == ShapeType::Capsule) &&
                               (b->type == ShapeType::Box || b->type == ShapeType::Cylinder ||
                                b->type == ShapeType::Capsule);
    if (needsManifold && limit > 1) {
        buildClippedManifold(a, ma, b, mb, result, contacts, limit);
    } else {
        appendContactUnique(contacts, result, limit);
    }
}

static std::vector<CollisionResult>
reduceContactManifoldSpatial(const std::vector<CollisionResult>& input, std::size_t maxCount) {
    if (input.size() <= maxCount)
        return input;
    std::vector<CollisionResult> selected;
    selected.reserve(maxCount);
    std::vector<unsigned char> used(input.size(), 0);
    std::size_t first = 0;
    for (std::size_t i = 1; i < input.size(); ++i)
        if (input[i].penetration > input[first].penetration)
            first = i;
    selected.push_back(input[first]);
    used[first] = 1;
    while (selected.size() < maxCount) {
        std::size_t best = input.size();
        dFloat bestScore = -1;
        for (std::size_t i = 0; i < input.size(); ++i) {
            if (used[i])
                continue;
            dFloat minDistance2 = std::numeric_limits<dFloat>::max();
            for (const auto& chosen : selected)
                minDistance2 = std::min(minDistance2, length2(input[i].point - chosen.point));
            // Farthest-point reduction preserves spatially separated supports on
            // compound bodies (such as chair or table legs) instead of clustering
            // all contacts on a single child shape.
            const dFloat score = minDistance2 + input[i].penetration * input[i].penetration *
                                                    static_cast<dFloat>(0.05);
            if (score > bestScore) {
                bestScore = score;
                best = i;
            }
        }
        if (best == input.size())
            break;
        used[best] = 1;
        selected.push_back(input[best]);
    }
    return selected;
}

static Matrix interpolatePose(const Matrix& a, const Matrix& b, dFloat t) {
    Matrix r;
    const auto lerp = [](dFloat x, dFloat y, dFloat t0) {
        return x + (y - x) * t0;
    };
    Vec3 x =
        normalized(Vec3{lerp(a.m[0], b.m[0], t), lerp(a.m[1], b.m[1], t), lerp(a.m[2], b.m[2], t)},
                   Vec3{1, 0, 0});
    Vec3 y0{lerp(a.m[4], b.m[4], t), lerp(a.m[5], b.m[5], t), lerp(a.m[6], b.m[6], t)};
    Vec3 y = normalized(y0 - x * dot(y0, x), Vec3{0, 1, 0});
    Vec3 z = normalized(cross(x, y), Vec3{0, 0, 1});
    const Vec3 z0{lerp(a.m[8], b.m[8], t), lerp(a.m[9], b.m[9], t), lerp(a.m[10], b.m[10], t)};
    if (dot(z, z0) < 0) {
        y = y * -1.0f;
        z = z * -1.0f;
    }
    r.m[0] = x.x;
    r.m[1] = x.y;
    r.m[2] = x.z;
    r.m[4] = y.x;
    r.m[5] = y.y;
    r.m[6] = y.z;
    r.m[8] = z.x;
    r.m[9] = z.y;
    r.m[10] = z.z;
    r.m[3] = r.m[7] = r.m[11] = 0;
    r.m[15] = 1;
    r.m[12] = lerp(a.m[12], b.m[12], t);
    r.m[13] = lerp(a.m[13], b.m[13], t);
    r.m[14] = lerp(a.m[14], b.m[14], t);
    return r;
}

static dFloat smallestFeature(const CollisionImpl* c) {
    if (!c)
        return static_cast<dFloat>(0.1);
    if (c->type == ShapeType::Compound) {
        dFloat result = std::numeric_limits<dFloat>::max();
        for (const auto* child : c->children)
            result = std::min(result, smallestFeature(child));
        return result == std::numeric_limits<dFloat>::max() ? static_cast<dFloat>(0.1) : result;
    }
    if (c->type == ShapeType::Sphere)
        return std::max<dFloat>(
            static_cast<dFloat>(0.01),
            std::min({std::abs(c->size.x), std::abs(c->size.y), std::abs(c->size.z)}));
    if (c->type == ShapeType::Box)
        return std::max<dFloat>(
            static_cast<dFloat>(0.01),
            std::min({std::abs(c->size.x), std::abs(c->size.y), std::abs(c->size.z)}));
    if (c->type == ShapeType::Cylinder || c->type == ShapeType::Capsule)
        return std::max<dFloat>(static_cast<dFloat>(0.01),
                                std::min(std::abs(c->size.x), std::abs(c->size.y)));
    return static_cast<dFloat>(0.1);
}

static bool sweptCollisionContacts(BodyImpl* a, BodyImpl* b,
                                   const std::unordered_map<BodyImpl*, Matrix>& startMatrices,
                                   std::vector<CollisionResult>& contacts, std::size_t limit,
                                   bool adaptiveCcdA = false, bool adaptiveCcdB = false,
                                   dFloat* outToi = nullptr) {
    if (!a || !b || !a->collision || !b->collision)
        return false;
    const auto ia = startMatrices.find(a), ib = startMatrices.find(b);
    const Matrix startA = ia == startMatrices.end() ? a->matrix : ia->second;
    const Matrix startB = ib == startMatrices.end() ? b->matrix : ib->second;
    const Matrix endA = a->matrix, endB = b->matrix;
    const bool movingA = (a->continuousCollision != 0 || adaptiveCcdA) && a->mass > kEpsilon;
    const bool movingB = (b->continuousCollision != 0 || adaptiveCcdB) && b->mass > kEpsilon;
    if (!movingA && !movingB)
        return false;
    const dFloat travelA =
        movingA ? length(bodyPosition(a) - Vec3{startA.m[12], startA.m[13], startA.m[14]}) : 0;
    const dFloat travelB =
        movingB ? length(bodyPosition(b) - Vec3{startB.m[12], startB.m[13], startB.m[14]}) : 0;
    const dFloat feature =
        std::min(movingA ? smallestFeature(a->collision) : std::numeric_limits<dFloat>::max(),
                 movingB ? smallestFeature(b->collision) : std::numeric_limits<dFloat>::max());
    const dFloat travel = std::max(travelA, travelB);
    if (!std::isfinite(travel) || travel <= kEpsilon)
        return false;

    const dFloat sampleSpacing =
        std::max<dFloat>(feature * static_cast<dFloat>(0.25), static_cast<dFloat>(0.0025));
    if (travel <= sampleSpacing)
        return false;

    // Pairs already overlapping at t = 0 stay on the discrete path; only
    // initially separated impacts or confirmed thin-barrier crossings rewind.
    std::vector<CollisionResult> startSample;
    startSample.reserve(limit);
    collectCollisionContacts(a->collision, multiply(startA, a->collision->offset), b->collision,
                             multiply(startB, b->collision->offset), startSample, limit);
    if (!startSample.empty()) {
        a->matrix = endA;
        b->matrix = endB;
        return false;
    }

    constexpr int kMaximumCcdSamples = 64;
    constexpr int kMinimumCcdSamples = 2;
    const dFloat requestedSamples = std::ceil(travel / sampleSpacing);
    const int steps = std::max(
        kMinimumCcdSamples,
        std::min(kMaximumCcdSamples,
                 static_cast<int>(std::min<dFloat>(requestedSamples, kMaximumCcdSamples))));
    if (a->world) {
        ++a->world->ccdPairAttempts;
        a->world->ccdMaxSamplesUsed = std::max(a->world->ccdMaxSamplesUsed, steps);
    }
    int hitStep = 0;
    dFloat hitT = 1;
    std::vector<CollisionResult> hitContacts;
    std::vector<CollisionResult> sample;
    sample.reserve(limit);
    for (int i = 1; i <= steps; i++) {
        if (a->world)
            ++a->world->ccdSamples;
        const dFloat t = static_cast<dFloat>(i) / static_cast<dFloat>(steps);
        if (movingA)
            a->matrix = interpolatePose(startA, endA, t);
        if (movingB)
            b->matrix = interpolatePose(startB, endB, t);
        sample.clear();
        collectCollisionContacts(a->collision, shapeMatrix(a, a->collision), b->collision,
                                 shapeMatrix(b, b->collision), sample, limit);
        if (!sample.empty()) {
            hitStep = i;
            hitT = t;
            hitContacts.swap(sample);
            sample.reserve(limit);
            break;
        }
    }
    if (hitStep == 0) {
        a->matrix = endA;
        b->matrix = endB;
        return false;
    }
    // Refine time of impact with six bisection iterations.
    dFloat low = static_cast<dFloat>(hitStep - 1) / static_cast<dFloat>(steps), high = hitT;
    constexpr int kCcdRefinementIterations = 6;
    for (int iteration = 0; iteration < kCcdRefinementIterations; iteration++) {
        if (a->world)
            ++a->world->ccdRefinementSamples;
        const dFloat mid = (low + high) * static_cast<dFloat>(0.5);
        if (movingA)
            a->matrix = interpolatePose(startA, endA, mid);
        if (movingB)
            b->matrix = interpolatePose(startB, endB, mid);
        sample.clear();
        collectCollisionContacts(a->collision, shapeMatrix(a, a->collision), b->collision,
                                 shapeMatrix(b, b->collision), sample, limit);
        if (sample.empty())
            low = mid;
        else {
            high = mid;
            hitContacts.swap(sample);
        }
    }
    if (movingA)
        a->matrix = interpolatePose(startA, endA, high);
    else
        a->matrix = endA;
    if (movingB)
        b->matrix = interpolatePose(startB, endB, high);
    else
        b->matrix = endB;
    if (outToi)
        *outToi = high;
    contacts.swap(hitContacts);
    return !contacts.empty();
}

static bool rayTriangle(const Vec3& p0, const Vec3& p1, const Vec3& a, const Vec3& b, const Vec3& c,
                        dFloat& t, Vec3& normal) {
    const Vec3 dir = p1 - p0, e1 = b - a, e2 = c - a;
    // Tree raycasts are front-face only: det = dot(e1, cross(dir, e2)).
    const Vec3 p = cross(dir, e2);
    const dFloat det = dot(e1, p);
    if (det <= kEpsilon)
        return false;
    const dFloat inv = 1.0f / det;
    const Vec3 tv = p0 - a;
    const dFloat u = dot(tv, p) * inv;
    if (u < 0 || u > 1)
        return false;
    const Vec3 q = cross(tv, e1);
    const dFloat v = dot(dir, q) * inv;
    if (v < 0 || u + v > 1)
        return false;
    const dFloat hit = dot(e2, q) * inv;
    if (hit < 0 || hit > 1)
        return false;
    t = hit;
    normal = normalized(cross(e1, e2));
    return true;
}

// Slab intersection test for a finite segment (t in [0, 1]) against an AABB.
static bool segmentIntersectsAabb(const Vec3& p0, const Vec3& p1, const Vec3& minimum,
                                  const Vec3& maximum) {
    const Vec3 d = p1 - p0;
    const dFloat pv[3] = {p0.x, p0.y, p0.z};
    const dFloat dv[3] = {d.x, d.y, d.z};
    const dFloat lo[3] = {minimum.x, minimum.y, minimum.z};
    const dFloat hi[3] = {maximum.x, maximum.y, maximum.z};
    dFloat tMin = 0, tMax = 1;
    for (int axis = 0; axis < 3; axis++) {
        if (std::abs(dv[axis]) < kEpsilon) {
            if (pv[axis] < lo[axis] || pv[axis] > hi[axis])
                return false;
            continue;
        }
        dFloat t0 = (lo[axis] - pv[axis]) / dv[axis];
        dFloat t1 = (hi[axis] - pv[axis]) / dv[axis];
        if (t0 > t1)
            std::swap(t0, t1);
        tMin = std::max(tMin, t0);
        tMax = std::min(tMax, t1);
        if (tMin > tMax)
            return false;
    }
    return tMax >= 0 && tMin <= 1;
}

static bool rayAabbLocal(const Vec3& p0, const Vec3& p1, const Vec3& ext, dFloat& t, Vec3& n) {
    // Do not report hits when the ray starts inside the box.
    if (std::abs(p0.x) < ext.x && std::abs(p0.y) < ext.y && std::abs(p0.z) < ext.z)
        return false;
    const Vec3 d = p1 - p0;
    dFloat lo = 0, hi = 1;
    Vec3 hitN{};
    bool hitFace = false;
    const dFloat pv[3] = {p0.x, p0.y, p0.z}, dv[3] = {d.x, d.y, d.z}, ev[3] = {ext.x, ext.y, ext.z};
    for (int i = 0; i < 3; i++) {
        if (std::abs(dv[i]) < kEpsilon) {
            if (pv[i] < -ev[i] || pv[i] > ev[i])
                return false;
            continue;
        }
        dFloat t1 = (-ev[i] - pv[i]) / dv[i], t2 = (ev[i] - pv[i]) / dv[i];
        dFloat sign = -1;
        if (t1 > t2) {
            std::swap(t1, t2);
            sign = 1;
        }
        if (t1 >= lo && (!hitFace || t1 > lo)) {
            lo = t1;
            hitFace = true;
            hitN = i == 0 ? Vec3{sign, 0, 0} : i == 1 ? Vec3{0, sign, 0} : Vec3{0, 0, sign};
        }
        hi = std::min(hi, t2);
        if (lo > hi)
            return false;
    }
    if (!hitFace || lo < 0 || lo > 1)
        return false;
    t = lo;
    n = hitN;
    return true;
}

struct RayHit {
    BodyImpl* body = nullptr;
    dFloat t = 1;
    Vec3 normal{};
    int attribute = 0;
};
static bool raySphereLocal(const Vec3& p0, const Vec3& p1, const Vec3& center, dFloat radius,
                           dFloat& t, Vec3& normal) {
    const Vec3 p = p0 - center, d = p1 - p0;
    const dFloat aa = dot(d, d), bb = static_cast<dFloat>(2) * dot(p, d),
                 cc = dot(p, p) - radius * radius;
    if (aa <= kEpsilon || cc < 0)
        return false;
    const dFloat disc = bb * bb - static_cast<dFloat>(4) * aa * cc;
    if (disc < 0)
        return false;
    const dFloat root = std::sqrt(std::max<dFloat>(0, disc));
    const dFloat t0 = (-bb - root) / (static_cast<dFloat>(2) * aa);
    if (t0 < 0 || t0 > 1)
        return false;
    t = t0;
    normal = normalized(p + d * t, Vec3{0, 1, 0});
    return true;
}

static bool rayEllipsoidLocal(const Vec3& p0, const Vec3& p1, const Vec3& radii, dFloat& t,
                              Vec3& normal) {
    if (radii.x <= kEpsilon || radii.y <= kEpsilon || radii.z <= kEpsilon)
        return false;
    const Vec3 a{p0.x / radii.x, p0.y / radii.y, p0.z / radii.z};
    const Vec3 b{p1.x / radii.x, p1.y / radii.y, p1.z / radii.z};
    const Vec3 d = b - a;
    const dFloat aa = dot(d, d), bb = static_cast<dFloat>(2) * dot(a, d), cc = dot(a, a) - 1;
    if (aa <= kEpsilon || cc < 0)
        return false;
    const dFloat disc = bb * bb - static_cast<dFloat>(4) * aa * cc;
    if (disc < 0)
        return false;
    const dFloat root = std::sqrt(std::max<dFloat>(0, disc));
    const dFloat t0 = (-bb - root) / (2 * aa);
    if (t0 < 0 || t0 > 1)
        return false;
    t = t0;
    const Vec3 p = a + d * t;
    normal = normalized(Vec3{p.x / radii.x, p.y / radii.y, p.z / radii.z});
    return true;
}

static bool rayCylinderLocal(const Vec3& p0, const Vec3& p1, dFloat radius, dFloat halfHeight,
                             dFloat& t, Vec3& normal) {
    // Cylinders are aligned along local X; ignore hits when starting inside.
    if (std::abs(p0.x) < halfHeight && (p0.y * p0.y + p0.z * p0.z) < radius * radius)
        return false;
    const Vec3 d = p1 - p0;
    bool hit = false;
    dFloat best = std::numeric_limits<dFloat>::max();
    Vec3 bestNormal{};
    const dFloat aa = d.y * d.y + d.z * d.z;
    if (aa > kEpsilon) {
        const dFloat bb = static_cast<dFloat>(2) * (p0.y * d.y + p0.z * d.z);
        const dFloat cc = p0.y * p0.y + p0.z * p0.z - radius * radius;
        const dFloat disc = bb * bb - static_cast<dFloat>(4) * aa * cc;
        if (disc >= 0) {
            const dFloat root = std::sqrt(std::max<dFloat>(0, disc));
            const dFloat rt = (-bb - root) / (2 * aa);
            if (rt >= 0 && rt <= 1) {
                const dFloat x = p0.x + d.x * rt;
                if (x >= -halfHeight - kEpsilon && x <= halfHeight + kEpsilon && rt < best) {
                    const Vec3 q = p0 + d * rt;
                    best = rt;
                    bestNormal = normalized(Vec3{0, q.y, q.z});
                    hit = true;
                }
            }
        }
    }
    if (std::abs(d.x) > kEpsilon)
        for (int sign : {-1, 1}) {
            if (d.x * static_cast<dFloat>(sign) >= 0)
                continue;  // front-face cap only
            const dFloat capX = sign * halfHeight;
            const dFloat rt = (capX - p0.x) / d.x;
            if (rt < 0 || rt > 1 || rt >= best)
                continue;
            const Vec3 q = p0 + d * rt;
            if (q.y * q.y + q.z * q.z <= radius * radius + kEpsilon) {
                best = rt;
                bestNormal = Vec3{static_cast<dFloat>(sign), 0, 0};
                hit = true;
            }
        }
    if (hit) {
        t = best;
        normal = bestNormal;
    }
    return hit;
}

static bool rayCapsuleLocal(const Vec3& p0, const Vec3& p1, dFloat radius, dFloat halfHeight,
                            dFloat& t, Vec3& normal) {
    const dFloat halfSegment = std::max<dFloat>(0, halfHeight - radius);
    if (halfSegment <= kEpsilon)
        return raySphereLocal(p0, p1, Vec3{}, radius, t, normal);
    const dFloat clampedX = std::max(-halfSegment, std::min(halfSegment, p0.x));
    const dFloat dx0 = p0.x - clampedX;
    if (dx0 * dx0 + p0.y * p0.y + p0.z * p0.z < radius * radius)
        return false;
    bool hit = false;
    dFloat best = std::numeric_limits<dFloat>::max();
    Vec3 bestNormal{};
    const Vec3 d = p1 - p0;
    const dFloat aa = d.y * d.y + d.z * d.z;
    if (aa > kEpsilon) {
        const dFloat bb = static_cast<dFloat>(2) * (p0.y * d.y + p0.z * d.z);
        const dFloat cc = p0.y * p0.y + p0.z * p0.z - radius * radius;
        const dFloat disc = bb * bb - static_cast<dFloat>(4) * aa * cc;
        if (disc >= 0) {
            const dFloat root = std::sqrt(std::max<dFloat>(0, disc));
            const dFloat rt = (-bb - root) / (2 * aa);
            if (rt >= 0 && rt <= 1 && rt < best) {
                const dFloat x = p0.x + d.x * rt;
                if (x >= -halfSegment - kEpsilon && x <= halfSegment + kEpsilon) {
                    const Vec3 q = p0 + d * rt;
                    best = rt;
                    bestNormal = normalized(Vec3{0, q.y, q.z});
                    hit = true;
                }
            }
        }
    }
    for (int sign : {-1, 1}) {
        dFloat rt;
        Vec3 nn;
        if (raySphereLocal(p0, p1, Vec3{sign * halfSegment, 0, 0}, radius, rt, nn) && rt < best) {
            best = rt;
            bestNormal = nn;
            hit = true;
        }
    }
    if (hit) {
        t = best;
        normal = bestNormal;
    }
    return hit;
}

static void rayCollision(const CollisionImpl* c, const Matrix& m, const Vec3& p0, const Vec3& p1,
                         std::vector<RayHit>& hits, BodyImpl* body) {
    if (!c || c->type == ShapeType::Null)
        return;
    if (c->type == ShapeType::Compound) {
        for (auto* child : c->children)
            rayCollision(child, multiply(m, child->offset), p0, p1, hits, body);
        return;
    }
    if (c->type == ShapeType::Tree) {
        // Traverse the local-space BVH built by NewtonTreeCollisionEndBuild so
        // only leaves intersected by the ray segment are tested.
        const Vec3 localP0 = inverseTransformPoint(m, p0);
        const Vec3 localP1 = inverseTransformPoint(m, p1);
        if (!c->treeBvhNodes.empty() && c->treeBoundsValid) {
            // Fixed-size stack avoids heap allocations during per-tick raycasts.
            std::array<int, 128> stack{};
            std::size_t stackSize = 1;
            stack[0] = 0;
            while (stackSize > 0) {
                const int nodeIndex = stack[--stackSize];
                if (nodeIndex < 0 || static_cast<std::size_t>(nodeIndex) >= c->treeBvhNodes.size())
                    continue;
                const TreeBvhNode& node = c->treeBvhNodes[static_cast<std::size_t>(nodeIndex)];
                if (!segmentIntersectsAabb(localP0, localP1, node.minimum, node.maximum))
                    continue;
                if (node.left < 0 && node.right < 0) {
                    const std::size_t end =
                        std::min(c->treeTriangleOrder.size(), node.first + node.count);
                    for (std::size_t i = node.first; i < end; i++) {
                        const Triangle& tri = c->triangles[c->treeTriangleOrder[i]];
                        dFloat t = 1;
                        Vec3 localNormal;
                        if (rayTriangle(localP0, localP1, tri.a, tri.b, tri.c, t, localNormal)) {
                            const Vec3 worldNormal = normalized(transformDirection(m, localNormal));
                            hits.push_back({body, t, worldNormal, tri.attribute});
                        }
                    }
                } else {
                    // Push the farther child first; hits are sorted by parameter afterward.
                    if (node.right >= 0 && stackSize < stack.size())
                        stack[stackSize++] = node.right;
                    if (node.left >= 0 && stackSize < stack.size())
                        stack[stackSize++] = node.left;
                }
            }
        } else {
            // Fallback linear scan if EndBuild has not been called yet.
            for (const auto& tri : c->triangles) {
                dFloat t = 1;
                Vec3 n;
                if (rayTriangle(p0, p1, transformPoint(m, tri.a), transformPoint(m, tri.b),
                                transformPoint(m, tri.c), t, n))
                    hits.push_back({body, t, n, tri.attribute});
            }
        }
        return;
    }
    const Vec3 l0 = inverseTransformPoint(m, p0), l1 = inverseTransformPoint(m, p1);
    dFloat t = 1;
    Vec3 ln{};
    bool hit = false;
    if (c->type == ShapeType::Sphere) {
        hit = rayEllipsoidLocal(
            l0, l1, Vec3{std::abs(c->size.x), std::abs(c->size.y), std::abs(c->size.z)}, t, ln);
    } else if (c->type == ShapeType::Cylinder) {
        hit = rayCylinderLocal(l0, l1, std::abs(c->size.x),
                               std::abs(c->size.y) * static_cast<dFloat>(0.5), t, ln);
    } else if (c->type == ShapeType::Capsule) {
        hit = rayCapsuleLocal(l0, l1, std::abs(c->size.x),
                              std::abs(c->size.y) * static_cast<dFloat>(0.5), t, ln);
    } else {
        const Vec3 e = halfExtents(c);
        hit = rayAabbLocal(l0, l1, e, t, ln);
    }
    if (hit)
        hits.push_back({body, t, normalized(transformDirection(m, ln)), 0});
}

static void populateContact(BodyImpl* a, BodyImpl* b, const CollisionResult& r, dFloat dt,
                            const MaterialPairImpl* material, ContactImpl& contact) {
    contact.bodyA = a;
    contact.bodyB = b;
    contact.point = r.point;
    contact.localPointA = a ? inverseTransformPoint(a->matrix, contact.point) : contact.point;
    contact.localPointB = b ? inverseTransformPoint(b->matrix, contact.point) : contact.point;
    contact.normal = normalized(r.normal);
    contact.penetration = r.penetration;
    contact.collisionId = r.attribute;

    // Evaluate relative velocity at the contact point, including angular terms.
    const Vec3 relative = pointVelocity(b, contact.point) - pointVelocity(a, contact.point);
    const dFloat normalVelocity = dot(relative, contact.normal);
    contact.initialNormalVelocity = normalVelocity;
    // Signed normal speed: positive when approaching, negative when separating.
    contact.normalSpeed = -normalVelocity;

    // Build a deterministic orthonormal tangent basis so both tangent axes
    // report meaningful velocities to material callbacks.
    const Vec3 seed =
        (std::abs(contact.normal.y) < static_cast<dFloat>(0.85)) ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    const Vec3 tangent0 = normalized(cross(seed, contact.normal), Vec3{1, 0, 0});
    const Vec3 tangent1 = normalized(cross(contact.normal, tangent0), Vec3{0, 0, 1});
    contact.tangentDirection[0] = tangent0;
    contact.tangentDirection[1] = tangent1;
    contact.tangentSpeed[0] = dot(relative, tangent0);
    contact.tangentSpeed[1] = dot(relative, tangent1);

    // Estimate contact force during manifold callbacks; the solver overwrites
    // this with the actual solved impulse force afterward.
    const dFloat invA = inverseMass(a), invB = inverseMass(b);
    const Vec3 rA = a ? contact.point - worldCenterOfMass(a) : Vec3{};
    const Vec3 rB = b ? contact.point - worldCenterOfMass(b) : Vec3{};
    const Vec3 n = contact.normal;
    const dFloat denom = invA + invB +
                         (a ? dot(n, cross(inverseInertiaWorld(a, cross(rA, n)), rA)) : 0) +
                         (b ? dot(n, cross(inverseInertiaWorld(b, cross(rB, n)), rB)) : 0);
    const dFloat elasticity =
        material ? std::max<dFloat>(0, std::min<dFloat>(1, material->elasticity)) : 0;
    const dFloat impulse =
        (normalVelocity < 0 && denom > kEpsilon) ? -(1 + elasticity) * normalVelocity / denom : 0;
    const dFloat invDt = dt > kEpsilon ? 1 / dt : 0;
    contact.force = n * (impulse * invDt);
}

static bool bodyParticipatesInJoint(const BodyImpl* body);
static void applyPositionImpulseAtPoint(BodyImpl* b, const Vec3& pseudoImpulse, const Vec3& point);

static bool restoreContactWarmStart(WorldImpl* world, ContactImpl& contact,
                                    std::vector<unsigned char>& used) {
    if (!world || !contact.bodyA || !contact.bodyB || world->contactWarmStart.empty())
        return false;
    const std::uint64_t idA = contact.bodyA->id, idB = contact.bodyB->id;
    const Vec3 n = normalized(contact.normal);
    std::size_t best = world->contactWarmStart.size();
    dFloat bestDistance2 = std::numeric_limits<dFloat>::max();
    for (std::size_t i = 0; i < world->contactWarmStart.size(); ++i) {
        if (i < used.size() && used[i])
            continue;
        const ContactWarmStartEntry& cached = world->contactWarmStart[i];
        if (cached.bodyAId != idA || cached.bodyBId != idB)
            continue;
        if (dot(n, normalized(cached.normal)) < static_cast<dFloat>(0.90))
            continue;
        const Vec3 oldA = transformPoint(contact.bodyA->matrix, cached.localPointA);
        const Vec3 oldB = transformPoint(contact.bodyB->matrix, cached.localPointB);
        const Vec3 oldPoint = (oldA + oldB) * static_cast<dFloat>(0.5);
        const dFloat d2 = length2(contact.point - oldPoint);
        // Keep the warm-start match radius tight so closely spaced contacts on
        // small props do not cross-match across opposite edges.
        if (d2 < bestDistance2 && d2 < static_cast<dFloat>(0.001225)) {  // 3.5 cm squared
            best = i;
            bestDistance2 = d2;
        }
    }
    if (best == world->contactWarmStart.size())
        return false;
    if (best < used.size())
        used[best] = 1;
    const ContactWarmStartEntry& cached = world->contactWarmStart[best];
    constexpr dFloat kWarmFactor = static_cast<dFloat>(0.85);
    contact.accumulatedNormalImpulse = std::max<dFloat>(0, cached.normalImpulse * kWarmFactor);
    const Vec3 t0 = normalized(
        contact.tangentDirection[0] - n * dot(contact.tangentDirection[0], n), Vec3{1, 0, 0});
    const Vec3 t1 = normalized(
        contact.tangentDirection[1] - n * dot(contact.tangentDirection[1], n), Vec3{0, 0, 1});
    contact.accumulatedTangentImpulse[0] = dot(cached.tangentImpulseWorld, t0) * kWarmFactor;
    contact.accumulatedTangentImpulse[1] = dot(cached.tangentImpulseWorld, t1) * kWarmFactor;
    return true;
}

static void applyContactWarmStart(ContactImpl& contact) {
    if (contact.disabled || !contact.bodyA || !contact.bodyB)
        return;
    const Vec3 n = normalized(contact.normal);
    const Vec3 t0 = normalized(
        contact.tangentDirection[0] - n * dot(contact.tangentDirection[0], n), Vec3{1, 0, 0});
    const Vec3 t1 = normalized(
        contact.tangentDirection[1] - n * dot(contact.tangentDirection[1], n), Vec3{0, 0, 1});
    const Vec3 impulse = n * contact.accumulatedNormalImpulse +
                         t0 * contact.accumulatedTangentImpulse[0] +
                         t1 * contact.accumulatedTangentImpulse[1];
    if (length2(impulse) <= kEpsilon * kEpsilon)
        return;
    applyImpulseAtPoint(contact.bodyA, impulse * -1.0f, contact.point);
    applyImpulseAtPoint(contact.bodyB, impulse, contact.point);
}

static bool peekCachedContactForce(const WorldImpl* world, const ContactImpl& contact,
                                   Vec3& outForce) {
    if (!world || !contact.bodyA || !contact.bodyB || world->contactWarmStart.empty())
        return false;
    const std::uint64_t idA = contact.bodyA->id, idB = contact.bodyB->id;
    const Vec3 n = normalized(contact.normal);
    std::size_t best = world->contactWarmStart.size();
    dFloat bestDistance2 = std::numeric_limits<dFloat>::max();
    for (std::size_t i = 0; i < world->contactWarmStart.size(); ++i) {
        const ContactWarmStartEntry& cached = world->contactWarmStart[i];
        if (cached.bodyAId != idA || cached.bodyBId != idB)
            continue;
        if (dot(n, normalized(cached.normal)) < static_cast<dFloat>(0.90))
            continue;
        const Vec3 oldA = transformPoint(contact.bodyA->matrix, cached.localPointA);
        const Vec3 oldB = transformPoint(contact.bodyB->matrix, cached.localPointB);
        const Vec3 oldPoint = (oldA + oldB) * static_cast<dFloat>(0.5);
        const dFloat d2 = length2(contact.point - oldPoint);
        if (d2 < bestDistance2 && d2 < static_cast<dFloat>(0.001225)) {
            best = i;
            bestDistance2 = d2;
        }
    }
    if (best == world->contactWarmStart.size())
        return false;
    outForce = world->contactWarmStart[best].solvedForceWorld;
    return true;
}

static ContactWarmStartEntry makeContactWarmStartEntry(const ContactImpl& contact, dFloat dt) {
    ContactWarmStartEntry cached;
    if (!contact.bodyA || !contact.bodyB)
        return cached;
    cached.bodyAId = contact.bodyA->id;
    cached.bodyBId = contact.bodyB->id;
    cached.localPointA = contact.localPointA;
    cached.localPointB = contact.localPointB;
    cached.normal = normalized(contact.normal);
    cached.normalImpulse = contact.accumulatedNormalImpulse;
    const Vec3 n = cached.normal;
    const Vec3 t0 = normalized(
        contact.tangentDirection[0] - n * dot(contact.tangentDirection[0], n), Vec3{1, 0, 0});
    const Vec3 t1 = normalized(
        contact.tangentDirection[1] - n * dot(contact.tangentDirection[1], n), Vec3{0, 0, 1});
    cached.tangentImpulseWorld =
        t0 * contact.accumulatedTangentImpulse[0] + t1 * contact.accumulatedTangentImpulse[1];
    const dFloat invDt = dt > kEpsilon ? static_cast<dFloat>(1) / dt : static_cast<dFloat>(0);
    cached.solvedForceWorld = (n * cached.normalImpulse + cached.tangentImpulseWorld) * invDt;
    return cached;
}

static dFloat contactEffectiveMass(const BodyImpl* a, const BodyImpl* b, const Vec3& point,
                                   const Vec3& axis) {
    const dFloat invMassA = inverseMass(a), invMassB = inverseMass(b);
    const Vec3 rA = a ? point - worldCenterOfMass(a) : Vec3{};
    const Vec3 rB = b ? point - worldCenterOfMass(b) : Vec3{};
    return invMassA + invMassB +
           (a ? dot(axis, cross(inverseInertiaWorld(a, cross(rA, axis)), rA)) : 0) +
           (b ? dot(axis, cross(inverseInertiaWorld(b, cross(rB, axis)), rB)) : 0);
}

static void solveContactConstraint(MaterialPairImpl* mat, ContactImpl& contact, dFloat dt) {
    if (contact.disabled)
        return;
    BodyImpl* a = contact.bodyA;
    BodyImpl* b = contact.bodyB;
    if (inverseMass(a) + inverseMass(b) <= 0)
        return;

    const Vec3 point = contact.point;
    const Vec3 n = normalized(contact.normal);
    const dFloat normalDenom = contactEffectiveMass(a, b, point, n);
    if (normalDenom <= kEpsilon)
        return;

    // Sequential-impulse normal constraint with clamped accumulated impulse.
    Vec3 relative = pointVelocity(b, point) - pointVelocity(a, point);
    const dFloat normalVelocity = dot(relative, n);
    const dFloat elasticity = std::max<dFloat>(
        0, std::min<dFloat>(1, contact.elasticity >= 0 ? contact.elasticity
                                                       : (mat ? mat->elasticity : 0)));
    const dFloat restitutionTarget = (contact.initialNormalVelocity < static_cast<dFloat>(-0.5))
                                         ? -elasticity * contact.initialNormalVelocity
                                         : 0;
    // Penetration is resolved separately via positional projection so overlap
    // never injects artificial velocity into resting or jointed contacts.
    const dFloat targetNormalVelocity = restitutionTarget + contact.normalAcceleration * dt;
    const dFloat softness =
        std::max<dFloat>(0, std::min<dFloat>(static_cast<dFloat>(0.95), contact.softness));
    const dFloat lambda = (targetNormalVelocity - normalVelocity) / (normalDenom * (1 + softness));
    const dFloat oldNormal = contact.accumulatedNormalImpulse;
    contact.accumulatedNormalImpulse = std::max<dFloat>(0, oldNormal + lambda);
    const dFloat deltaNormal = contact.accumulatedNormalImpulse - oldNormal;
    if (std::abs(deltaNormal) > kEpsilon) {
        applyImpulseAtPoint(a, n * (-deltaNormal), point);
        applyImpulseAtPoint(b, n * deltaNormal, point);
    }
    contact.force = n * (contact.accumulatedNormalImpulse / std::max<dFloat>(dt, kEpsilon));

    // Accumulate tangent impulses across iterations and clamp against the total
    // accumulated normal impulse so static friction holds across solver passes.
    relative = pointVelocity(b, point) - pointVelocity(a, point);
    const dFloat normalBudget = contact.accumulatedNormalImpulse;
    if (normalBudget > kEpsilon) {
        Vec3 tangents[2];
        dFloat candidates[2] = {contact.accumulatedTangentImpulse[0],
                                contact.accumulatedTangentImpulse[1]};
        dFloat staticMu[2] = {0, 0}, kineticMu[2] = {0, 0};
        bool valid[2] = {false, false};
        for (int i = 0; i < 2; i++) {
            if (!contact.frictionEnabled[i])
                continue;
            tangents[i] =
                normalized(contact.tangentDirection[i] - n * dot(contact.tangentDirection[i], n),
                           i == 0 ? Vec3{1, 0, 0} : Vec3{0, 0, 1});
            const dFloat denom = contactEffectiveMass(a, b, point, tangents[i]);
            if (denom <= kEpsilon)
                continue;
            const dFloat tangentVelocity = dot(relative, tangents[i]);
            const dFloat delta = (-tangentVelocity + contact.tangentAcceleration[i] * dt) / denom;
            candidates[i] += delta;
            staticMu[i] =
                std::max<dFloat>(0, contact.staticFriction[i] >= 0
                                        ? contact.staticFriction[i]
                                        : (mat ? mat->staticFriction : static_cast<dFloat>(0.3)));
            kineticMu[i] =
                std::max<dFloat>(0, contact.kineticFriction[i] >= 0
                                        ? contact.kineticFriction[i]
                                        : (mat ? mat->kineticFriction : static_cast<dFloat>(0.3)));
            valid[i] = true;
        }

        const int frictionModel = (a && a->world) ? a->world->frictionModel
                                                  : ((b && b->world) ? b->world->frictionModel : 1);
        if (frictionModel == 0) {
            // Friction model 0 uses an isotropic (circular) Coulomb cone across
            // both tangent axes; model 1 clamps each tangent axis independently.
            const auto ellipseRatio = [&](const dFloat mu[2]) {
                dFloat q = 0;
                for (int i = 0; i < 2; i++)
                    if (valid[i]) {
                        const dFloat bound = normalBudget * mu[i];
                        if (bound <= kEpsilon) {
                            if (std::abs(candidates[i]) > kEpsilon)
                                return std::numeric_limits<dFloat>::max();
                        } else {
                            const dFloat normalizedImpulse = candidates[i] / bound;
                            q += normalizedImpulse * normalizedImpulse;
                        }
                    }
                return std::sqrt(q);
            };
            dFloat ratio = ellipseRatio(staticMu);
            if (ratio > 1)
                ratio = ellipseRatio(kineticMu);
            const dFloat scale =
                ratio > 1 ? static_cast<dFloat>(1) / ratio : static_cast<dFloat>(1);
            for (int i = 0; i < 2; i++)
                if (valid[i])
                    candidates[i] *= scale;
        } else {
            for (int i = 0; i < 2; i++)
                if (valid[i]) {
                    const dFloat staticLimit = normalBudget * staticMu[i];
                    if (std::abs(candidates[i]) > staticLimit) {
                        const dFloat kineticLimit = normalBudget * kineticMu[i];
                        candidates[i] =
                            std::max(-kineticLimit, std::min(kineticLimit, candidates[i]));
                    }
                }
        }

        for (int i = 0; i < 2; i++)
            if (valid[i]) {
                const dFloat deltaTangent = candidates[i] - contact.accumulatedTangentImpulse[i];
                contact.accumulatedTangentImpulse[i] = candidates[i];
                if (std::abs(deltaTangent) > kEpsilon) {
                    applyImpulseAtPoint(a, tangents[i] * (-deltaTangent), point);
                    applyImpulseAtPoint(b, tangents[i] * deltaTangent, point);
                }
            }
    }
}

static bool bodyParticipatesInJoint(const BodyImpl* body) {
    return body && body->jointAttachmentCount != 0;
}

static dFloat remainingContactPenetration(const ContactImpl& contact) {
    const Vec3 n = normalized(contact.normal);
    const Vec3 pA =
        contact.bodyA ? transformPoint(contact.bodyA->matrix, contact.localPointA) : contact.point;
    const Vec3 pB =
        contact.bodyB ? transformPoint(contact.bodyB->matrix, contact.localPointB) : contact.point;
    // Measure remaining penetration from how far the stored anchors have separated.
    return std::max<dFloat>(0, contact.penetration - dot(pB - pA, n));
}

static void projectJointedContactPosition(ContactImpl& contact, dFloat relaxation) {
    if (contact.disabled)
        return;
    BodyImpl* a = contact.bodyA;
    BodyImpl* b = contact.bodyB;
    if (!bodyParticipatesInJoint(a) && !bodyParticipatesInJoint(b))
        return;
    const dFloat depth = remainingContactPenetration(contact) - static_cast<dFloat>(0.0010);
    if (depth <= 0)
        return;
    const Vec3 n = normalized(contact.normal);
    const Vec3 pA = a ? transformPoint(a->matrix, contact.localPointA) : contact.point;
    const Vec3 pB = b ? transformPoint(b->matrix, contact.localPointB) : contact.point;
    const Vec3 rA = a ? pA - worldCenterOfMass(a) : Vec3{};
    const Vec3 rB = b ? pB - worldCenterOfMass(b) : Vec3{};
    const dFloat invA = inverseMass(a), invB = inverseMass(b);
    const dFloat denom = invA + invB +
                         (a ? dot(n, cross(inverseInertiaWorld(a, cross(rA, n)), rA)) : 0) +
                         (b ? dot(n, cross(inverseInertiaWorld(b, cross(rB, n)), rB)) : 0);
    if (denom <= kEpsilon)
        return;
    const dFloat lambda = std::min<dFloat>(static_cast<dFloat>(0.03), depth * relaxation) / denom;
    applyPositionImpulseAtPoint(a, n * (-lambda), pA);
    applyPositionImpulseAtPoint(b, n * lambda, pB);
}

static void correctFreeContactPosition(ContactImpl& contact) {
    if (contact.disabled)
        return;
    BodyImpl* a = contact.bodyA;
    BodyImpl* b = contact.bodyB;
    // Jointed bodies resolve contact penetration through solver impulses rather
    // than direct translation, preventing contact projection from pulling
    // pivots apart.
    const dFloat invA = (!bodyParticipatesInJoint(a)) ? inverseMass(a) : 0;
    const dFloat invB = (!bodyParticipatesInJoint(b)) ? inverseMass(b) : 0;
    const dFloat sum = invA + invB;
    if (sum <= kEpsilon)
        return;
    // Recompute remaining depth after each correction so multi-point manifolds
    // do not over-correct the same overlap.
    const dFloat depth =
        std::max<dFloat>(0, remainingContactPenetration(contact) - static_cast<dFloat>(0.001));
    if (depth <= 0)
        return;
    const dFloat correction =
        std::min<dFloat>(static_cast<dFloat>(0.05), depth * static_cast<dFloat>(0.35)) / sum;
    const Vec3 n = normalized(contact.normal);
    if (invA > 0)
        setBodyPosition(a, bodyPosition(a) - n * (correction * invA));
    if (invB > 0)
        setBodyPosition(b, bodyPosition(b) + n * (correction * invB));
}

static Vec3 jointAxisWorld(const JointImpl* j) {
    if (!j)
        return Vec3{0, 1, 0};
    return j->parent ? normalized(transformDirection(j->parent->matrix, j->parentLocalAxis),
                                  j->baseWorldAxis)
                     : normalized(j->baseWorldAxis);
}

static Vec3 jointTangentWorld(const JointImpl* j, bool child) {
    if (!j)
        return Vec3{1, 0, 0};
    if (child && j->child)
        return normalized(transformDirection(j->child->matrix, j->childLocalTangent),
                          j->baseWorldTangent);
    if (j->parent)
        return normalized(transformDirection(j->parent->matrix, j->parentLocalTangent),
                          j->baseWorldTangent);
    return j->baseWorldTangent;
}

static void updateJointCoordinates(JointImpl* j) {
    if (!j || !j->child)
        return;
    const Vec3 axis = jointAxisWorld(j);
    const Vec3 childPivot = transformPoint(j->child->matrix, j->childLocalPivot);
    const Vec3 parentPivot =
        j->parent ? transformPoint(j->parent->matrix, j->parentLocalPivot) : j->pivot;
    j->position = dot(childPivot - parentPivot, axis);
    const Vec3 relativeVelocity =
        pointVelocity(j->child, childPivot) - pointVelocity(j->parent, parentPivot);
    j->linearSpeed = dot(relativeVelocity, axis);
    j->angularSpeed = dot(j->child->omega - (j->parent ? j->parent->omega : Vec3{}), axis);
    const dFloat measured =
        signedPlanarAngle(axis, jointTangentWorld(j, false), jointTangentWorld(j, true));
    const dFloat delta = std::atan2(std::sin(measured - j->previousMeasuredAngle),
                                    std::cos(measured - j->previousMeasuredAngle));
    j->angle += delta;
    j->previousMeasuredAngle = measured;
}

static dFloat jointSolverRelaxation(const JointImpl* j) {
    if (!j)
        return static_cast<dFloat>(1);
    // Map Newton's default stiffness (0.9) to full Gauss-Seidel relaxation so
    // multi-link chains converge cleanly, while preserving softer (< 0.9) joints.
    return std::max<dFloat>(0, std::min<dFloat>(1, j->stiffness / static_cast<dFloat>(0.9)));
}

static void solveLinearJointAxis(JointImpl* j, const Vec3& axis, const Vec3& /*error*/,
                                 dFloat /*dt*/) {
    BodyImpl* a = j->child;
    BodyImpl* b = j->parent;
    const Vec3 n = normalized(axis);
    const dFloat invA = inverseMass(a), invB = inverseMass(b);
    const Vec3 pA = transformPoint(a->matrix, j->childLocalPivot);
    const Vec3 pB = b ? transformPoint(b->matrix, j->parentLocalPivot) : j->pivot;
    const Vec3 rA = pA - worldCenterOfMass(a), rB = b ? pB - worldCenterOfMass(b) : Vec3{};
    const dFloat denom = invA + invB +
                         (a ? dot(n, cross(inverseInertiaWorld(a, cross(rA, n)), rA)) : 0) +
                         (b ? dot(n, cross(inverseInertiaWorld(b, cross(rB, n)), rB)) : 0);
    if (denom <= kEpsilon)
        return;
    // Velocity-only pivot constraint; geometric drift is corrected in the
    // positional projection pass so loaded joint chains do not gain energy.
    const dFloat rel = dot(pointVelocity(a, pA) - pointVelocity(b, pB), n);
    const dFloat impulse = (rel / denom) * jointSolverRelaxation(j);
    applyImpulseAtPoint(a, n * (-impulse), pA);
    applyImpulseAtPoint(b, n * impulse, pB);
}

static void solveAngularJointAxis(JointImpl* j, const Vec3& axis, dFloat /*angularError*/,
                                  dFloat /*dt*/) {
    BodyImpl* a = j->child;
    BodyImpl* b = j->parent;
    const Vec3 n = normalized(axis);
    const Vec3 relOmega = a->omega - (b ? b->omega : Vec3{});
    const dFloat denom =
        dot(n, inverseInertiaWorld(a, n)) + (b ? dot(n, inverseInertiaWorld(b, n)) : 0);
    if (denom <= kEpsilon)
        return;
    const dFloat impulse = (dot(relOmega, n) / denom) * jointSolverRelaxation(j);
    applyAngularImpulse(a, n * (-impulse));
    applyAngularImpulse(b, n * impulse);
}

static void solveOneSidedAngularLimitAxis(JointImpl* j, const Vec3& axis, bool blockNegative) {
    BodyImpl* a = j->child;
    BodyImpl* b = j->parent;
    const Vec3 n = normalized(axis);
    const Vec3 relOmega = a->omega - (b ? b->omega : Vec3{});
    const dFloat w = dot(relOmega, n);
    if (blockNegative ? (w >= 0) : (w <= 0))
        return;
    const dFloat denom =
        dot(n, inverseInertiaWorld(a, n)) + (b ? dot(n, inverseInertiaWorld(b, n)) : 0);
    if (denom <= kEpsilon)
        return;
    const dFloat impulse = (w / denom) * jointSolverRelaxation(j);
    applyAngularImpulse(a, n * (-impulse));
    applyAngularImpulse(b, n * impulse);
}

static void rotateBodyPositionOnly(BodyImpl* b, const Vec3& angularDelta) {
    if (!b || b->mass <= kEpsilon || !b->active || b->sleeping ||
        length2(angularDelta) <= kEpsilon * kEpsilon)
        return;
    const Vec3 comBefore = worldCenterOfMass(b);
    rotateMatrix(b->matrix, angularDelta, static_cast<dFloat>(1));
    const Vec3 comAfter = worldCenterOfMass(b);
    setBodyPosition(b, bodyPosition(b) + (comBefore - comAfter));
}

static void applyPositionImpulseAtPoint(BodyImpl* b, const Vec3& pseudoImpulse, const Vec3& point) {
    const dFloat invM = inverseMass(b);
    if (!b || invM <= 0)
        return;
    const Vec3 r = point - worldCenterOfMass(b);
    setBodyPosition(b, bodyPosition(b) + pseudoImpulse * invM);
    rotateBodyPositionOnly(b, inverseInertiaWorld(b, cross(r, pseudoImpulse)));
}

static void applyAngularPositionImpulse(BodyImpl* b, const Vec3& pseudoAngularImpulse) {
    if (!b || inverseMass(b) <= 0)
        return;
    rotateBodyPositionOnly(b, inverseInertiaWorld(b, pseudoAngularImpulse));
}

static void projectLinearJointAxis(JointImpl* j, const Vec3& rawAxis, dFloat relaxation) {
    BodyImpl* a = j->child;
    BodyImpl* b = j->parent;
    const Vec3 axis = normalized(rawAxis);
    const Vec3 pA = transformPoint(a->matrix, j->childLocalPivot);
    const Vec3 pB = b ? transformPoint(b->matrix, j->parentLocalPivot) : j->pivot;
    const Vec3 rA = pA - worldCenterOfMass(a), rB = b ? pB - worldCenterOfMass(b) : Vec3{};
    const dFloat invA = inverseMass(a), invB = inverseMass(b);
    const dFloat denom = invA + invB +
                         (a ? dot(axis, cross(inverseInertiaWorld(a, cross(rA, axis)), rA)) : 0) +
                         (b ? dot(axis, cross(inverseInertiaWorld(b, cross(rB, axis)), rB)) : 0);
    if (denom <= kEpsilon)
        return;
    const dFloat error = dot(pA - pB, axis);
    if (std::abs(error) <= static_cast<dFloat>(1.0e-5))
        return;
    const dFloat lambda = -error * relaxation * j->stiffness / denom;
    applyPositionImpulseAtPoint(a, axis * lambda, pA);
    applyPositionImpulseAtPoint(b, axis * (-lambda), pB);
}

static void projectAngularJointAxis(JointImpl* j, const Vec3& rawAxis, dFloat angleError,
                                    dFloat relaxation) {
    BodyImpl* a = j->child;
    BodyImpl* b = j->parent;
    const Vec3 axis = normalized(rawAxis);
    const dFloat denom =
        dot(axis, inverseInertiaWorld(a, axis)) + (b ? dot(axis, inverseInertiaWorld(b, axis)) : 0);
    if (denom <= kEpsilon || std::abs(angleError) <= static_cast<dFloat>(1.0e-5))
        return;
    const dFloat lambda = angleError * relaxation * j->stiffness / denom;
    applyAngularPositionImpulse(a, axis * lambda);
    applyAngularPositionImpulse(b, axis * (-lambda));
}

static void projectJointPosition(JointImpl* j, dFloat relaxation) {
    if (!j || !j->child)
        return;
    BodyImpl* a = j->child;
    BodyImpl* b = j->parent;
    const Vec3 axis = jointAxisWorld(j);
    Vec3 tangent0 = jointTangentWorld(j, false) - axis * dot(jointTangentWorld(j, false), axis);
    if (length2(tangent0) <= kEpsilon) {
        const Vec3 seed =
            std::abs(axis.y) < static_cast<dFloat>(0.9) ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
        tangent0 = cross(axis, seed);
    }
    tangent0 = normalized(tangent0, Vec3{1, 0, 0});
    const Vec3 tangent1 = normalized(cross(axis, tangent0), Vec3{0, 0, 1});
    const bool sliderLike = j->type == JointType::Slider || j->type == JointType::Corkscrew;
    if (sliderLike) {
        projectLinearJointAxis(j, tangent0, relaxation);
        projectLinearJointAxis(j, tangent1, relaxation);
    } else {
        projectLinearJointAxis(j, Vec3{1, 0, 0}, relaxation);
        projectLinearJointAxis(j, Vec3{0, 1, 0}, relaxation);
        projectLinearJointAxis(j, Vec3{0, 0, 1}, relaxation);
    }

    const Vec3 childAxis = normalized(transformDirection(a->matrix, j->childLocalAxis), axis);
    const Vec3 parentAxis =
        b ? normalized(transformDirection(b->matrix, j->parentLocalAxis), j->baseWorldAxis)
          : j->baseWorldAxis;
    if (j->type == JointType::Hinge || j->type == JointType::Corkscrew ||
        j->type == JointType::Universal) {
        const Vec3 c = cross(childAxis, parentAxis);
        const dFloat sinAngle = length(c);
        if (sinAngle > static_cast<dFloat>(1.0e-6)) {
            const dFloat angle = std::atan2(
                sinAngle, std::max<dFloat>(-1, std::min<dFloat>(1, dot(childAxis, parentAxis))));
            projectAngularJointAxis(j, c / sinAngle, angle, relaxation);
        }
    } else if (j->type == JointType::Slider) {
        const Vec3 c = cross(childAxis, parentAxis);
        const dFloat sinAngle = length(c);
        if (sinAngle > static_cast<dFloat>(1.0e-6)) {
            const dFloat angle = std::atan2(
                sinAngle, std::max<dFloat>(-1, std::min<dFloat>(1, dot(childAxis, parentAxis))));
            projectAngularJointAxis(j, c / sinAngle, angle, relaxation);
        }
        const Vec3 pTangent = normalized(
            jointTangentWorld(j, false) - parentAxis * dot(jointTangentWorld(j, false), parentAxis),
            tangent0);
        const Vec3 cTangent = normalized(
            jointTangentWorld(j, true) - parentAxis * dot(jointTangentWorld(j, true), parentAxis),
            pTangent);
        const dFloat twist = signedPlanarAngle(parentAxis, pTangent, cTangent);
        projectAngularJointAxis(j, parentAxis, -twist, relaxation);
    } else if (j->type == JointType::Ball) {
        if (j->maxConeAngle > 0) {
            const Vec3 c = cross(childAxis, parentAxis);
            const dFloat sinAngle = length(c);
            const dFloat cone = std::atan2(
                sinAngle, std::max<dFloat>(-1, std::min<dFloat>(1, dot(childAxis, parentAxis))));
            if (cone > j->maxConeAngle && sinAngle > static_cast<dFloat>(1.0e-6))
                projectAngularJointAxis(j, c / sinAngle, cone - j->maxConeAngle, relaxation);
        }
        if (j->maxTwistAngle > 0) {
            const Vec3 pTangent = jointTangentWorld(j, false);
            const Vec3 cTangent = jointTangentWorld(j, true);
            const dFloat twist = signedPlanarAngle(axis, pTangent, cTangent);
            const dFloat limited = std::max(-j->maxTwistAngle, std::min(j->maxTwistAngle, twist));
            if (std::abs(twist - limited) > static_cast<dFloat>(1.0e-5))
                projectAngularJointAxis(j, axis, -(twist - limited), relaxation);
        }
    } else if (j->type == JointType::UpVector) {
        const Vec3 up = normalized(j->baseWorldAxis);
        const Vec3 current = normalized(transformDirection(a->matrix, j->childLocalAxis), up);
        const Vec3 c = cross(current, up);
        const dFloat sinAngle = length(c);
        if (sinAngle > static_cast<dFloat>(1.0e-6)) {
            const dFloat angle =
                std::atan2(sinAngle, std::max<dFloat>(-1, std::min<dFloat>(1, dot(current, up))));
            projectAngularJointAxis(j, c / sinAngle, angle, relaxation);
        }
    }
}

static Matrix orthonormalizedMatrix(const dFloat* input) {
    Matrix result(input);
    Vec3 x = normalized(Vec3{result.m[0], result.m[1], result.m[2]}, Vec3{1, 0, 0});
    Vec3 yRaw{result.m[4], result.m[5], result.m[6]};
    Vec3 y = normalized(yRaw - x * dot(yRaw, x), Vec3{0, 1, 0});
    if (std::abs(dot(x, y)) > static_cast<dFloat>(0.999)) {
        const Vec3 seed = std::abs(x.y) < static_cast<dFloat>(0.9) ? Vec3{0, 1, 0} : Vec3{0, 0, 1};
        y = normalized(cross(seed, x), Vec3{0, 1, 0});
    }
    Vec3 z = normalized(cross(x, y), Vec3{0, 0, 1});
    y = normalized(cross(z, x), y);
    result.m[0] = x.x;
    result.m[1] = x.y;
    result.m[2] = x.z;
    result.m[4] = y.x;
    result.m[5] = y.y;
    result.m[6] = y.z;
    result.m[8] = z.x;
    result.m[9] = z.y;
    result.m[10] = z.z;
    result.m[3] = result.m[7] = result.m[11] = 0;
    result.m[15] = 1;
    return result;
}

static bool bodiesCanCollide(const WorldImpl* w, const BodyImpl* a, const BodyImpl* b) {
    if (!w || !a || !b)
        return false;
    for (const auto* joint : w->joints) {
        if (!joint || joint->collisionState)
            continue;
        const bool direct =
            (joint->child == a && joint->parent == b) || (joint->child == b && joint->parent == a);
        if (direct)
            return false;
    }
    return true;
}

static void solveJoint(JointImpl* j, dFloat dt, bool callbackPass) {
    if (!j || !j->child)
        return;
    BodyImpl* a = j->child;
    BodyImpl* b = j->parent;
    updateJointCoordinates(j);
    const Vec3 axis = jointAxisWorld(j);
    const Vec3 tangent0 = normalized(
        jointTangentWorld(j, false) - axis * dot(jointTangentWorld(j, false), axis), Vec3{1, 0, 0});
    const Vec3 tangent1 = normalized(cross(axis, tangent0), Vec3{0, 0, 1});
    const Vec3 pA = transformPoint(a->matrix, j->childLocalPivot);
    const Vec3 pB = b ? transformPoint(b->matrix, j->parentLocalPivot) : j->pivot;
    const Vec3 error = pA - pB;
    const dFloat invA = inverseMass(a), invB = inverseMass(b), sum = invA + invB;
    Vec3 linearError = error;
    const bool sliderLike = j->type == JointType::Slider || j->type == JointType::Corkscrew;
    if (sliderLike)
        linearError -= axis * dot(linearError, axis);
    if (sum > 0) {
        // Solve pivot velocity constraints iteratively; positional drift is
        // corrected separately via rigid angular+linear pseudo-impulses.
        if (sliderLike) {
            solveLinearJointAxis(j, tangent0, linearError, dt);
            solveLinearJointAxis(j, tangent1, linearError, dt);
        } else {
            solveLinearJointAxis(j, Vec3{1, 0, 0}, linearError, dt);
            solveLinearJointAxis(j, Vec3{0, 1, 0}, linearError, dt);
            solveLinearJointAxis(j, Vec3{0, 0, 1}, linearError, dt);
        }
    }

    // All constrained angular axes use impulse-based damping and frame alignment.
    const Vec3 childAxis =
        j->child ? normalized(transformDirection(a->matrix, j->childLocalAxis), axis) : axis;
    const Vec3 parentAxis =
        b ? normalized(transformDirection(b->matrix, j->parentLocalAxis), j->baseWorldAxis)
          : j->baseWorldAxis;
    if (j->type == JointType::Hinge || j->type == JointType::Corkscrew ||
        j->type == JointType::Universal) {
        // Use parent x child so the angular correction rotates the child axis
        // back toward the parent hinge axis.
        const Vec3 axisError = cross(parentAxis, childAxis);
        solveAngularJointAxis(j, tangent0, dot(axisError, tangent0), dt);
        solveAngularJointAxis(j, tangent1, dot(axisError, tangent1), dt);
    } else if (j->type == JointType::Slider) {
        // Lock all three angular DOFs in the joint frame: align the child pin
        // to the parent pin (two swing rows) and eliminate twist about the pin.
        const Vec3 parentTangent = normalized(
            jointTangentWorld(j, false) - parentAxis * dot(jointTangentWorld(j, false), parentAxis),
            tangent0);
        const Vec3 parentBitangent = normalized(cross(parentAxis, parentTangent), tangent1);
        const Vec3 childTangentRaw = jointTangentWorld(j, true);
        const Vec3 childTangent = normalized(
            childTangentRaw - childAxis * dot(childTangentRaw, childAxis), parentTangent);
        const Vec3 axisError = cross(parentAxis, childAxis);
        solveAngularJointAxis(j, parentTangent, dot(axisError, parentTangent), dt);
        solveAngularJointAxis(j, parentBitangent, dot(axisError, parentBitangent), dt);
        const dFloat twist = signedPlanarAngle(parentAxis, parentTangent, childTangent);
        solveAngularJointAxis(j, parentAxis, twist, dt);
    } else if (j->type == JointType::Ball) {
        if (j->maxConeAngle > 0) {
            const dFloat d = std::max<dFloat>(-1, std::min<dFloat>(1, dot(childAxis, parentAxis)));
            const dFloat cone = std::acos(d);
            if (cone > j->maxConeAngle) {
                // One-sided cone limit: block motion further outside the cone
                // while leaving rebound back inside unconstrained.
                const Vec3 coneAxis = normalized(cross(childAxis, parentAxis), tangent0);
                solveOneSidedAngularLimitAxis(j, coneAxis, true);
            }
        }
        if (j->maxTwistAngle > 0) {
            const dFloat twist =
                signedPlanarAngle(axis, jointTangentWorld(j, false), jointTangentWorld(j, true));
            if (twist > j->maxTwistAngle)
                solveOneSidedAngularLimitAxis(j, axis, false);
            else if (twist < -j->maxTwistAngle)
                solveOneSidedAngularLimitAxis(j, axis, true);
        }
    } else if (j->type == JointType::UpVector) {
        const Vec3 up = normalized(j->baseWorldAxis);
        const Vec3 current = normalized(transformDirection(a->matrix, j->childLocalAxis), up);
        const Vec3 err = cross(current, up);
        solveAngularJointAxis(j, tangent0, dot(err, tangent0), dt);
        solveAngularJointAxis(j, tangent1, dot(err, tangent1), dt);
    }

    if (callbackPass) {
        // Corkscrew and universal callbacks receive a 2-element descriptor array
        // initialized with +-1e15 force limits and return an active-axis bitmask.
        constexpr dFloat kDefaultJointLimit = static_cast<dFloat>(1.0e15);
        NewtonHingeSliderUpdateDesc desc[2]{};
        for (int di = 0; di < 2; ++di) {
            desc[di].m_accel = 0;
            desc[di].m_minFriction = -kDefaultJointLimit;
            desc[di].m_maxFriction = kDefaultJointLimit;
            desc[di].m_timestep = dt;
        }
        unsigned limited = 0;
        if (j->type == JointType::Hinge && j->hingeCallback)
            limited = j->hingeCallback(jointHandle(j), &desc[0]);
        else if (j->type == JointType::Slider && j->sliderCallback)
            limited = j->sliderCallback(jointHandle(j), &desc[0]);
        else if (j->type == JointType::Corkscrew && j->corkscrewCallback)
            limited = j->corkscrewCallback(jointHandle(j), desc);
        else if (j->type == JointType::Universal && j->universalCallback)
            limited = j->universalCallback(jointHandle(j), desc);
        j->callbackLimitActive = limited != 0;
        j->activeCallbackMask = limited;
        j->requestedAcceleration = limited ? desc[0].m_accel : 0;
        j->requestedMinFriction = desc[0].m_minFriction;
        j->requestedMaxFriction = desc[0].m_maxFriction;
        j->activeLimitAccumImp[0] = 0;
        j->activeLimitAccumImp[1] = 0;
        const dFloat relax = jointSolverRelaxation(j);
        updateJointCoordinates(j);
        for (int di = 0; di < 2; ++di) {
            j->activeLimitMinImp[di] = desc[di].m_minFriction * dt;
            j->activeLimitMaxImp[di] = desc[di].m_maxFriction * dt;
            dFloat curSpeed = 0;
            if (j->type == JointType::Hinge || (j->type == JointType::Corkscrew && di == 1))
                curSpeed = j->angularSpeed;
            else if (j->type == JointType::Slider || (j->type == JointType::Corkscrew && di == 0))
                curSpeed = j->linearSpeed;
            else if (j->type == JointType::Universal) {
                const Vec3 rowAx = di == 0 ? axis : normalized(j->pin1);
                curSpeed = dot(a->omega - (b ? b->omega : Vec3{}), rowAx);
            }
            j->activeLimitTargetSpeed[di] = curSpeed + desc[di].m_accel * dt * relax;
        }
    }
    if (j->activeCallbackMask && dt > kEpsilon) {
        const auto applyAngularRow = [&](int di, const Vec3& rowAxis) {
            const dFloat invIA = dot(rowAxis, inverseInertiaWorld(a, rowAxis));
            const dFloat invIB = b ? dot(rowAxis, inverseInertiaWorld(b, rowAxis)) : 0;
            const dFloat invISum = invIA + invIB;
            if (invISum <= kEpsilon)
                return;
            const dFloat curOmega = dot(a->omega - (b ? b->omega : Vec3{}), rowAxis);
            const dFloat deltaImp = (j->activeLimitTargetSpeed[di] - curOmega) / invISum;
            dFloat nextAcc = j->activeLimitAccumImp[di] + deltaImp;
            if (j->activeLimitMinImp[di] <= j->activeLimitMaxImp[di])
                nextAcc =
                    std::max(j->activeLimitMinImp[di], std::min(j->activeLimitMaxImp[di], nextAcc));
            const dFloat applied = nextAcc - j->activeLimitAccumImp[di];
            j->activeLimitAccumImp[di] = nextAcc;
            if (std::abs(applied) > kEpsilon) {
                if (invIA > 0)
                    applyAngularImpulse(a, rowAxis * applied);
                if (invIB > 0)
                    applyAngularImpulse(b, rowAxis * (-applied));
            }
        };
        const auto applyLinearRow = [&](int di, const Vec3& rowAxis) {
            const dFloat invSum = invA + invB;
            if (invSum <= kEpsilon)
                return;
            const Vec3 curPA = transformPoint(a->matrix, j->childLocalPivot);
            const Vec3 curPB = b ? transformPoint(b->matrix, j->parentLocalPivot) : j->pivot;
            const dFloat curLin = dot(pointVelocity(a, curPA) - pointVelocity(b, curPB), rowAxis);
            const dFloat deltaImp = (j->activeLimitTargetSpeed[di] - curLin) / invSum;
            dFloat nextAcc = j->activeLimitAccumImp[di] + deltaImp;
            if (j->activeLimitMinImp[di] <= j->activeLimitMaxImp[di])
                nextAcc =
                    std::max(j->activeLimitMinImp[di], std::min(j->activeLimitMaxImp[di], nextAcc));
            const dFloat applied = nextAcc - j->activeLimitAccumImp[di];
            j->activeLimitAccumImp[di] = nextAcc;
            if (std::abs(applied) > kEpsilon) {
                if (invA > 0)
                    a->velocity += rowAxis * (applied * invA);
                if (invB > 0)
                    b->velocity -= rowAxis * (applied * invB);
            }
        };
        if (j->type == JointType::Hinge) {
            applyAngularRow(0, axis);
        } else if (j->type == JointType::Slider) {
            applyLinearRow(0, axis);
        } else if (j->type == JointType::Corkscrew) {
            if ((j->activeCallbackMask & 1u) != 0)
                applyLinearRow(0, axis);
            if ((j->activeCallbackMask & 2u) != 0)
                applyAngularRow(1, axis);
        } else if (j->type == JointType::Universal) {
            if ((j->activeCallbackMask & 1u) != 0)
                applyAngularRow(0, axis);
            if ((j->activeCallbackMask & 2u) != 0)
                applyAngularRow(1, normalized(j->pin1));
        }
    }
    updateJointCoordinates(j);
    j->force = sum > 0
                   ? error * (j->stiffness * static_cast<dFloat>(1) / std::max(dt * dt, kEpsilon))
                   : Vec3{};
}

}  // namespace

extern "C" {

NewtonWorld* NewtonCreate(NewtonAllocMemory mallocFunc, NewtonFreeMemory freeFunc) {
    (void)mallocFunc;
    (void)freeFunc;
    auto* w = new (std::nothrow) WorldImpl();
    if (!w)
        return nullptr;
    // Default material pair (group 0 against group 0) is collidable with modest friction.
    (void)materialPair(w, 0, 0);
    return worldHandle(w);
}

void NewtonDestroyAllBodies(const NewtonWorld* worldHandleArg) {
    WorldImpl* w = worldOf(worldHandleArg);
    if (!w)
        return;
    while (!w->bodies.empty())
        NewtonDestroyBody(worldHandle(w), bodyHandle(w->bodies.back()));
}

void NewtonDestroy(const NewtonWorld* worldHandleArg) {
    WorldImpl* w = worldOf(worldHandleArg);
    if (!w)
        return;
    NewtonDestroyAllBodies(worldHandleArg);
    while (!w->joints.empty())
        NewtonDestroyJoint(worldHandle(w), jointHandle(w->joints.back()));
    // Detach compound child lists before deleting surviving collisions so
    // unordered teardown never dereferences an already-deleted child shape.
    std::vector<CollisionImpl*> remaining(w->collisions.begin(), w->collisions.end());
    w->collisions.clear();
    for (auto* c : remaining)
        if (c) {
            c->children.clear();
            c->world = nullptr;
            delete c;
        }
    delete w;
}

void NewtonUpdate(const NewtonWorld* worldHandleArg, dFloat timestep) {
    WorldImpl* w = worldOf(worldHandleArg);
    if (!w || !std::isfinite(timestep))
        return;
    const dFloat requestedTimestep = timestep;
    // Clamp target substep size to [1 ms, 1/60 s] to match Newton 1.53.
    const dFloat frameTimestep = std::max<dFloat>(
        static_cast<dFloat>(0.001), std::min<dFloat>(static_cast<dFloat>(1.0 / 60.0), timestep));
    // Subdivide dt into evenly spaced internal steps based on minFrameRate
    // (matching NewtonUpdate's rounding behavior).
    const dFloat schedulingInterval = w->minimumFrameRate + static_cast<dFloat>(1.0e-10);
    const dFloat stepRatio =
        frameTimestep / std::max<dFloat>(schedulingInterval, std::numeric_limits<dFloat>::min());
    const int substepCount = std::isfinite(stepRatio)
                                 ? static_cast<int>(std::max<dFloat>(
                                       0, std::min<dFloat>(1000, std::nearbyint(stepRatio))))
                                 : 0;
    const std::uint64_t updateId = ++w->updateCount;
    if (substepCount <= 0) {
        traceStartupLog(
            updateId,
            "update %llu world=%p skipped requested_dt=%.9g clamped_dt=%.9g interval=%.9g ratio=%.9g substeps=0\n",
            static_cast<unsigned long long>(updateId), static_cast<const void*>(worldHandle(w)),
            static_cast<double>(requestedTimestep), static_cast<double>(frameTimestep),
            static_cast<double>(schedulingInterval), static_cast<double>(stepRatio));
        return;
    }
    const dFloat timestepPerSubstep = frameTimestep / static_cast<dFloat>(substepCount);
    for (int substepIndex = 0; substepIndex < substepCount; ++substepIndex) {
        timestep = timestepPerSubstep;
        w->timestep = timestep;
        const auto updateStart = std::chrono::steady_clock::now();
        auto stageStart = updateStart;
        traceStartupLog(
            updateId,
            "update %llu world=%p substep=%d/%d begin requested_dt=%.9g frame_dt=%.9g dt=%.9g bodies=%zu joints=%zu solver=%d friction=%d platform=%d interval=%.9g ratio=%.9g\n",
            static_cast<unsigned long long>(updateId), static_cast<const void*>(worldHandle(w)),
            substepIndex + 1, substepCount, static_cast<double>(requestedTimestep),
            static_cast<double>(frameTimestep), static_cast<double>(timestep), w->bodies.size(),
            w->joints.size(), w->solverModel, w->frictionModel, w->platformArchitecture,
            static_cast<double>(schedulingInterval), static_cast<double>(stepRatio));
        // Build connected joint islands so articulated chains wake and sleep as
        // cohesive units rather than link by link.
        std::unordered_map<BodyImpl*, std::vector<BodyImpl*>> jointNeighbours;
        for (const JointImpl* j : w->joints) {
            if (!j || !j->child || j->child->mass <= kEpsilon)
                continue;
            auto& childNeighbours = jointNeighbours[j->child];
            if (j->parent && j->parent->mass > kEpsilon && j->parent != j->child) {
                childNeighbours.push_back(j->parent);
                jointNeighbours[j->parent].push_back(j->child);
            }
        }
        std::vector<std::vector<BodyImpl*>> jointIslands;
        std::unordered_set<BodyImpl*> jointVisited;
        jointVisited.reserve(jointNeighbours.size());
        for (BodyImpl* body : w->bodies) {
            if (!body || !jointNeighbours.count(body) || !jointVisited.insert(body).second)
                continue;
            jointIslands.emplace_back();
            auto& group = jointIslands.back();
            group.push_back(body);
            for (std::size_t idx = 0; idx < group.size(); ++idx)
                for (BodyImpl* neighbour : jointNeighbours[group[idx]])
                    if (jointVisited.insert(neighbour).second)
                        group.push_back(neighbour);
        }
        std::unordered_set<BodyImpl*> multiLinkBodies, longChainBodies;
        std::unordered_map<BodyImpl*, std::size_t> jointIslandId;
        jointIslandId.reserve(jointVisited.size());
        for (std::size_t gi = 0; gi < jointIslands.size(); ++gi) {
            const auto& group = jointIslands[gi];
            for (BodyImpl* body : group)
                jointIslandId[body] = gi;
            if (group.size() > 1)
                for (BodyImpl* body : group)
                    multiLinkBodies.insert(body);
            if (group.size() >= 5)
                for (BodyImpl* body : group)
                    longChainBodies.insert(body);
        }
        const auto inSameJointIsland = [&](const BodyImpl* x, const BodyImpl* y) -> bool {
            if (!x || !y || x == y)
                return false;
            const auto ix = jointIslandId.find(const_cast<BodyImpl*>(x));
            if (ix == jointIslandId.end())
                return false;
            const auto iy = jointIslandId.find(const_cast<BodyImpl*>(y));
            return iy != jointIslandId.end() && ix->second == iy->second;
        };
        // Gather external forces across the entire island before evaluating wake
        // conditions so stationary links wake alongside moving neighbors.
        for (BodyImpl* b : w->bodies)
            if (b && b->mass > kEpsilon && b->active && b->forceCallback)
                b->forceCallback(bodyHandle(b));
        // Newton scales internal freeze thresholds by 0.2 for equilibrium checks.
        constexpr dFloat kFreezeThresholdScale = static_cast<dFloat>(0.2);
        for (const auto& group : jointIslands) {
            if (group.size() < 2)
                continue;
            bool islandMoving = false;
            for (BodyImpl* b : group)
                if (b->active) {
                    const Vec3 linearDelta = (b->force - b->equilibriumForce) / b->mass;
                    const Vec3 angularDelta =
                        inverseInertiaWorldRaw(b, b->torque - b->equilibriumTorque);
                    if (!b->sleeping ||
                        length2(linearDelta) > b->freezeSpeed2 * kFreezeThresholdScale ||
                        length2(angularDelta) > b->freezeOmega2 * kFreezeThresholdScale) {
                        islandMoving = true;
                        break;
                    }
                }
            if (!islandMoving)
                continue;
            for (BodyImpl* b : group) {
                if (!b->active) {
                    b->active = 1;
                    if (b->activationCallback)
                        b->activationCallback(bodyHandle(b), 1);
                    if (b->forceCallback)
                        b->forceCallback(bodyHandle(b));
                }
                if (b->sleeping) {
                    b->sleeping = 0;
                    b->freezeCounter = 0;
                }
            }
        }
        std::unordered_map<BodyImpl*, Matrix> startMatrices;
        startMatrices.reserve(w->bodies.size());
        std::unordered_map<BodyImpl*, std::pair<Vec3, Vec3>> startVelocities;
        startVelocities.reserve(w->bodies.size());
        for (auto* b : w->bodies)
            if (b) {
                startMatrices.emplace(b, b->matrix);
                startVelocities.emplace(b, std::make_pair(b->velocity, b->omega));
            }
        // Integrate predictively to generate candidate collision poses; final
        // transforms are committed from start poses using solver-corrected
        // velocities so static friction and joints prevent per-step drift.
        std::unordered_set<BodyImpl*> predictedBodies;
        predictedBodies.reserve(w->bodies.size());
        for (auto* b : w->bodies) {
            if (!b || b->mass <= kEpsilon || !b->active) {
                if (b) {
                    b->force = {};
                    b->torque = {};
                }
                continue;
            }
            // Island force callbacks have already run above.

            // For bodies still in equilibrium, check external forces before waking
            // them into the full solver so resting props stay quiet under small
            // disturbances.
            if (b->sleeping) {
                const Vec3 deltaLinearAcceleration = (b->force - b->equilibriumForce) / b->mass;
                const Vec3 deltaAngularAcceleration =
                    inverseInertiaWorldRaw(b, b->torque - b->equilibriumTorque);
                const bool wake =
                    length2(deltaLinearAcceleration) > b->freezeSpeed2 * kFreezeThresholdScale ||
                    length2(deltaAngularAcceleration) > b->freezeOmega2 * kFreezeThresholdScale;
                if (wake) {
                    b->sleeping = 0;
                    b->freezeCounter = 0;
                } else {
                    // Return undisturbed equilibrium bodies to the inactive set.
                    if (b->autoFreeze && b->active) {
                        b->active = 0;
                        if (b->activationCallback)
                            b->activationCallback(bodyHandle(b), 0);
                    }
                    b->force = {};
                    b->torque = {};
                    continue;
                }
            }
            if (b->mass > kEpsilon) {
                b->velocity += b->force * (timestep / b->mass);
                b->velocity = b->velocity / (1 + b->linearViscosity * timestep / b->mass);
                // Newton applies linear damping per step as 1 - damping * 0.02.
                b->velocity = b->velocity *
                              std::max<dFloat>(0, 1 - b->linearDamping * static_cast<dFloat>(0.02));
                const Vec3 localTorque = inverseTransformDirection(b->matrix, b->torque);
                Vec3 localAngularAcceleration{
                    b->inertia[0] > kEpsilon ? localTorque.x / b->inertia[0] : 0,
                    b->inertia[1] > kEpsilon ? localTorque.y / b->inertia[1] : 0,
                    b->inertia[2] > kEpsilon ? localTorque.z / b->inertia[2] : 0};
                Vec3 worldAngularAcceleration =
                    transformDirection(b->matrix, localAngularAcceleration);
                b->omega += worldAngularAcceleration * timestep;
                // Apply per-axis angular damping in body-local space so asymmetric
                // damping coefficients remain orientation-independent.
                Vec3 localOmega = inverseTransformDirection(b->matrix, b->omega);
                const dFloat angularDrag = b->angularViscosity * timestep;
                if (b->inertia[0] > kEpsilon)
                    localOmega.x /= 1 + angularDrag / b->inertia[0];
                if (b->inertia[1] > kEpsilon)
                    localOmega.y /= 1 + angularDrag / b->inertia[1];
                if (b->inertia[2] > kEpsilon)
                    localOmega.z /= 1 + angularDrag / b->inertia[2];
                localOmega.x *=
                    std::max<dFloat>(0, 1 - b->angularDamping[0] * static_cast<dFloat>(0.02));
                localOmega.y *=
                    std::max<dFloat>(0, 1 - b->angularDamping[1] * static_cast<dFloat>(0.02));
                localOmega.z *=
                    std::max<dFloat>(0, 1 - b->angularDamping[2] * static_cast<dFloat>(0.02));
                b->omega = transformDirection(b->matrix, localOmega);
                predictedBodies.insert(b);
                const Vec3 comBefore = worldCenterOfMass(b);
                rotateMatrix(b->matrix, b->omega, timestep);
                const Vec3 comAfterRotation = transformPoint(b->matrix, b->centreOfMass);
                setBodyPosition(b, bodyPosition(b) + (comBefore - comAfterRotation) +
                                       b->velocity * timestep);
            }
        }
        stageStart = std::chrono::steady_clock::now();
        traceStartupLog(
            updateId, "update %llu world=%p substep=%d/%d integrated elapsed_ms=%.3f\n",
            static_cast<unsigned long long>(updateId), static_cast<const void*>(worldHandle(w)),
            substepIndex + 1, substepCount,
            std::chrono::duration<double, std::milli>(stageStart - updateStart).count());
        w->ccdPairAttempts = 0;
        w->ccdSamples = 0;
        w->ccdRefinementSamples = 0;
        w->ccdMaxSamplesUsed = 0;

        // Enable swept CCD only when a small dynamic body moves far enough in one
        // substep to risk tunneling through thin geometry.
        std::unordered_set<BodyImpl*> fastCcdBodies;
        fastCcdBodies.reserve(8);
        for (BodyImpl* body : predictedBodies) {
            if (!body || !body->collision || body->collision->type == ShapeType::Tree ||
                body->mass <= kEpsilon)
                continue;
            const auto start = startMatrices.find(body);
            if (start == startMatrices.end())
                continue;
            // Measure displacement at the center of mass so rotating bodies with
            // an offset local origin do not trigger false CCD sweeps.
            const Vec3 startCom = transformPoint(start->second, body->centreOfMass);
            const Vec3 delta = worldCenterOfMass(body) - startCom;
            const dFloat feature = smallestFeature(body->collision);
            if (feature > static_cast<dFloat>(0.25))
                continue;  // skip large bodies from adaptive CCD
            const dFloat sweepThreshold = std::max<dFloat>(
                static_cast<dFloat>(0.040),
                std::min<dFloat>(static_cast<dFloat>(0.060), feature * static_cast<dFloat>(0.65)));
            if (length2(delta) > sweepThreshold * sweepThreshold)
                fastCcdBodies.insert(body);
        }
        struct BodyBounds {
            Vec3 minimum{}, maximum{};
            bool valid = false;
        };
        std::vector<BodyBounds> bodyBounds(w->bodies.size());
        for (std::size_t index = 0; index < w->bodies.size(); ++index) {
            BodyImpl* body = w->bodies[index];
            if (body && body->collision && body->collision->type != ShapeType::Null) {
                const dFloat inf = std::numeric_limits<dFloat>::max();
                bodyBounds[index].minimum = Vec3{inf, inf, inf};
                bodyBounds[index].maximum = Vec3{-inf, -inf, -inf};
                bodyBounds[index].valid =
                    bodyAabb(body, bodyBounds[index].minimum, bodyBounds[index].maximum);
                if (bodyBounds[index].valid) {
                    const Vec3& lo = bodyBounds[index].minimum;
                    const Vec3& hi = bodyBounds[index].maximum;
                    bodyBounds[index].valid = std::isfinite(lo.x) && std::isfinite(lo.y) &&
                                              std::isfinite(lo.z) && std::isfinite(hi.x) &&
                                              std::isfinite(hi.y) && std::isfinite(hi.z) &&
                                              lo.x <= hi.x && lo.y <= hi.y && lo.z <= hi.z;
                }
                // Use swept AABBs (start U end) in the broadphase for CCD bodies
                // so fast-moving pairs crossing thin surfaces are not missed.
                if (bodyBounds[index].valid &&
                    (body->continuousCollision || fastCcdBodies.count(body)) &&
                    body->mass > kEpsilon) {
                    const auto startIt = startMatrices.find(body);
                    if (startIt != startMatrices.end()) {
                        const Matrix endMatrix = body->matrix;
                        body->matrix = startIt->second;
                        Vec3 startMin{inf, inf, inf}, startMax{-inf, -inf, -inf};
                        const bool startValid = bodyAabb(body, startMin, startMax);
                        body->matrix = endMatrix;
                        if (startValid) {
                            includeAabbPoint(startMin, bodyBounds[index].minimum,
                                             bodyBounds[index].maximum);
                            includeAabbPoint(startMax, bodyBounds[index].minimum,
                                             bodyBounds[index].maximum);
                        }
                    }
                }
            }
        }
        // Broadphase via x-axis sweep-and-prune with y/z overlap filtering.
        // Candidate pairs are sorted back into body-creation order for
        // deterministic callback sequencing.
        std::vector<std::size_t> sortedBodyIndices;
        sortedBodyIndices.reserve(w->bodies.size());
        for (std::size_t i = 0; i < w->bodies.size(); ++i) {
            const BodyImpl* body = w->bodies[i];
            if (body && body->collision && body->collision->type != ShapeType::Null &&
                bodyBounds[i].valid)
                sortedBodyIndices.push_back(i);
        }
        std::sort(sortedBodyIndices.begin(), sortedBodyIndices.end(),
                  [&bodyBounds](std::size_t lhs, std::size_t rhs) {
                      if (bodyBounds[lhs].minimum.x == bodyBounds[rhs].minimum.x)
                          return lhs < rhs;
                      return bodyBounds[lhs].minimum.x < bodyBounds[rhs].minimum.x;
                  });
        // Track active movable and immobile intervals separately with expiry heaps
        // so overlapping static bodies never incur O(N^2) static-vs-static checks.
        using ExpiringBody = std::pair<dFloat, std::size_t>;
        std::priority_queue<ExpiringBody, std::vector<ExpiringBody>, std::greater<ExpiringBody>>
            expiry;
        std::unordered_set<std::size_t> activeAll;
        std::unordered_set<std::size_t> activeMovable;
        activeAll.reserve(sortedBodyIndices.size());
        activeMovable.reserve(sortedBodyIndices.size());
        std::vector<std::pair<std::size_t, std::size_t>> candidatePairs;
        std::size_t broadphaseComparisons = 0;
        for (const std::size_t currentIndex : sortedBodyIndices) {
            const BodyBounds& currentBounds = bodyBounds[currentIndex];
            while (!expiry.empty() && expiry.top().first < currentBounds.minimum.x) {
                const std::size_t expired = expiry.top().second;
                expiry.pop();
                activeAll.erase(expired);
                activeMovable.erase(expired);
            }
            const BodyImpl* currentBody = w->bodies[currentIndex];
            const bool currentMovable =
                currentBody->mass > kEpsilon && currentBody->active && !currentBody->sleeping;
            const auto& previousBodies = currentMovable ? activeAll : activeMovable;
            for (const std::size_t previousIndex : previousBodies) {
                ++broadphaseComparisons;
                const BodyImpl* previousBody = w->bodies[previousIndex];
                if (!aabbOverlap(bodyBounds[previousIndex].minimum,
                                 bodyBounds[previousIndex].maximum, currentBounds.minimum,
                                 currentBounds.maximum))
                    continue;
                if (!bodiesCanCollide(w, previousBody, currentBody))
                    continue;
                const auto& mat =
                    materialPair(w, previousBody->materialId, currentBody->materialId);
                if (mat.collidable)
                    candidatePairs.emplace_back(std::min(previousIndex, currentIndex),
                                                std::max(previousIndex, currentIndex));
            }
            activeAll.insert(currentIndex);
            if (currentMovable)
                activeMovable.insert(currentIndex);
            expiry.emplace(bodyBounds[currentIndex].maximum.x, currentIndex);
        }
        std::sort(candidatePairs.begin(), candidatePairs.end());
        candidatePairs.erase(std::unique(candidatePairs.begin(), candidatePairs.end()),
                             candidatePairs.end());
        const auto broadphaseEnd = std::chrono::steady_clock::now();
        traceStartupLog(
            updateId,
            "update %llu world=%p substep=%d/%d bounds_and_broadphase elapsed_ms=%.3f candidates=%zu valid_bodies=%zu comparisons=%zu\n",
            static_cast<unsigned long long>(updateId), static_cast<const void*>(worldHandle(w)),
            substepIndex + 1, substepCount,
            std::chrono::duration<double, std::milli>(broadphaseEnd - stageStart).count(),
            candidatePairs.size(), sortedBodyIndices.size(), broadphaseComparisons);
        stageStart = broadphaseEnd;

        struct SolverContact {
            MaterialPairImpl* material = nullptr;
            ContactImpl contact{};
        };
        std::vector<SolverContact> solverContacts;
        solverContacts.reserve(candidatePairs.size() * 2);
        std::vector<unsigned char> warmStartUsed(w->contactWarmStart.size(), 0);
        // Track each CCD body's earliest time of impact so post-solve integration
        // advances the remaining (1 - toi) * dt smoothly after impact.
        std::unordered_map<BodyImpl*, dFloat> ccdResolvedToi;
        ccdResolvedToi.reserve(8);

        std::size_t pairIndex = 0, testedPairs = 0, contactPairs = 0, contactCount = 0;
        for (const auto& candidate : candidatePairs) {
            const std::size_t i = candidate.first, k = candidate.second;
            BodyImpl* a = w->bodies[i];
            BodyImpl* b = w->bodies[k];
            auto& mat = materialPair(w, a->materialId, b->materialId);
            if (tracePairEnabled())
                tracePairLog("update %llu world=%p pair_begin index=%zu bodyA=%llu bodyB=%llu\n",
                             static_cast<unsigned long long>(updateId),
                             static_cast<const void*>(worldHandle(w)), pairIndex,
                             static_cast<unsigned long long>(a->id),
                             static_cast<unsigned long long>(b->id));
            ++testedPairs;
            ++pairIndex;
            std::vector<CollisionResult> results;
            // Gather contacts across all compound children before spatial reduction.
            const std::size_t contactCandidateLimit = (a->collision->type == ShapeType::Compound ||
                                                       b->collision->type == ShapeType::Compound)
                                                          ? 32u
                                                          : 8u;
            collectCollisionContacts(a->collision, shapeMatrix(a, a->collision), b->collision,
                                     shapeMatrix(b, b->collision), results, contactCandidateLimit);
            const bool fastA = fastCcdBodies.count(a) != 0, fastB = fastCcdBodies.count(b) != 0;
            // Check for thin-barrier side-crossing without disturbing persistent
            // resting or sliding contacts.
            bool crossedContactSide = false;
            if (!results.empty() &&
                (a->continuousCollision || b->continuousCollision || fastA || fastB)) {
                const auto startA = startMatrices.find(a), startB = startMatrices.find(b);
                const Vec3 moveA =
                    startA != startMatrices.end()
                        ? worldCenterOfMass(a) - transformPoint(startA->second, a->centreOfMass)
                        : Vec3{};
                const Vec3 moveB =
                    startB != startMatrices.end()
                        ? worldCenterOfMass(b) - transformPoint(startB->second, b->centreOfMass)
                        : Vec3{};
                const Vec3 relativeMotion = moveB - moveA;
                const dFloat minimumFeature =
                    std::min(smallestFeature(a->collision), smallestFeature(b->collision));
                const dFloat threshold = std::max<dFloat>(
                    static_cast<dFloat>(0.004), minimumFeature * static_cast<dFloat>(0.35));
                for (const CollisionResult& resultCandidate : results) {
                    if (dot(relativeMotion, resultCandidate.normal) > threshold) {
                        crossedContactSide = true;
                        break;
                    }
                }
            }
            if (mat.continuous &&
                (a->continuousCollision || b->continuousCollision || fastA || fastB) &&
                (results.empty() || fastA || fastB || crossedContactSide)) {
                std::vector<CollisionResult> swept;
                dFloat hitToi = 1;
                const bool sweptHit = sweptCollisionContacts(
                    a, b, startMatrices, swept, contactCandidateLimit, fastA, fastB, &hitToi);
                if (sweptHit) {
                    results.swap(swept);
                    if ((a->continuousCollision || fastA) && a->mass > kEpsilon) {
                        auto it = ccdResolvedToi.find(a);
                        if (it == ccdResolvedToi.end() || hitToi < it->second)
                            ccdResolvedToi[a] = hitToi;
                    }
                    if ((b->continuousCollision || fastB) && b->mass > kEpsilon) {
                        auto it = ccdResolvedToi.find(b);
                        if (it == ccdResolvedToi.end() || hitToi < it->second)
                            ccdResolvedToi[b] = hitToi;
                    }
                } else if (results.empty() || crossedContactSide) {
                    // Keep same-side resting overlaps on the discrete path; only
                    // rewind if the body tunneled through or crossed to the far side.
                    const auto ia = startMatrices.find(a), ib = startMatrices.find(b);
                    const Matrix startA = ia == startMatrices.end() ? a->matrix : ia->second;
                    const Matrix startB = ib == startMatrices.end() ? b->matrix : ib->second;
                    std::vector<CollisionResult> startContacts;
                    startContacts.reserve(contactCandidateLimit);
                    collectCollisionContacts(a->collision, multiply(startA, a->collision->offset),
                                             b->collision, multiply(startB, b->collision->offset),
                                             startContacts, contactCandidateLimit);
                    if (!startContacts.empty()) {
                        bool flippedOrMissed = results.empty();
                        if (!flippedOrMissed) {
                            bool anySameSide = false;
                            for (const auto& rc : results) {
                                for (const auto& sc : startContacts) {
                                    if (dot(normalized(rc.normal), normalized(sc.normal)) >
                                        static_cast<dFloat>(-0.25)) {
                                        anySameSide = true;
                                        break;
                                    }
                                }
                                if (anySameSide)
                                    break;
                            }
                            flippedOrMissed = !anySameSide;
                        }
                        if (flippedOrMissed) {
                            results.swap(startContacts);
                        }
                    }
                }
            }
            if (results.empty()) {
                if (tracePairEnabled())
                    tracePairLog("update %llu pair_end index=%zu contacts=0\n",
                                 static_cast<unsigned long long>(updateId), pairIndex - 1);
                continue;
            }
            ++contactPairs;
            contactCount += results.size();

            // Bracket every colliding pair with Begin -> Process* -> End each step
            // so HPL1's static pair pointers remain valid across callbacks.
            MaterialViewImpl view{w, &mat, nullptr, timestep, false};
            if (mat.begin && mat.begin(reinterpret_cast<const NewtonMaterial*>(&view),
                                       bodyHandle(a), bodyHandle(b)) == 0) {
                continue;
            }

            // Reduce to a compact manifold while keeping spatially separated supports.
            std::stable_sort(results.begin(), results.end(),
                             [](const CollisionResult& x, const CollisionResult& y) {
                                 return x.penetration > y.penetration;
                             });
            std::vector<CollisionResult> manifold = reduceContactManifoldSpatial(results, 4);
            const std::size_t manifoldCount = manifold.size();
            for (std::size_t ri = 0; ri < manifoldCount; ri++) {
                ContactImpl contact;
                populateContact(a, b, manifold[ri], timestep, &mat, contact);
                // Report the previous step's solved force for persistent contacts.
                Vec3 cachedForce{};
                if (peekCachedContactForce(w, contact, cachedForce))
                    contact.force = cachedForce;
                contact.softness = mat.softness;
                contact.elasticity = mat.elasticity;
                contact.staticFriction[0] = contact.staticFriction[1] = mat.staticFriction;
                contact.kineticFriction[0] = contact.kineticFriction[1] = mat.kineticFriction;
                contact.frictionEnabled[0] = mat.frictionEnabled[0];
                contact.frictionEnabled[1] = mat.frictionEnabled[1];
                view.contact = &contact;
                view.disabled = false;
                if (mat.process) {
                    const int keep = mat.process(reinterpret_cast<const NewtonMaterial*>(&view),
                                                 reinterpret_cast<const NewtonContact*>(&contact));
                    if (!keep)
                        contact.disabled = true;
                }
                if (view.disabled)
                    contact.disabled = true;

                // Wake sleeping dynamic bodies on contact with an active body so
                // momentum transfers on the same substep.
                if (!contact.disabled) {
                    const bool liveA = a->mass > kEpsilon && a->active && !a->sleeping;
                    const bool liveB = b->mass > kEpsilon && b->active && !b->sleeping;
                    if (a->mass > kEpsilon && (!a->active || a->sleeping) && liveB) {
                        const bool wasInactive = !a->active;
                        a->active = 1;
                        a->sleeping = 0;
                        a->freezeCounter = 0;
                        predictedBodies.insert(a);
                        if (wasInactive && a->activationCallback)
                            a->activationCallback(bodyHandle(a), 1);
                    }
                    if (b->mass > kEpsilon && (!b->active || b->sleeping) && liveA) {
                        const bool wasInactive = !b->active;
                        b->active = 1;
                        b->sleeping = 0;
                        b->freezeCounter = 0;
                        predictedBodies.insert(b);
                        if (wasInactive && b->activationCallback)
                            b->activationCallback(bodyHandle(b), 1);
                    }
                    (void)restoreContactWarmStart(w, contact, warmStartUsed);
                    solverContacts.push_back(SolverContact{&mat, contact});
                }
                if (a->collision->type == ShapeType::Tree && a->collision->treeCallback) {
                    const dFloat verts[9] = {
                        results[ri].point.x, results[ri].point.y, results[ri].point.z,
                        results[ri].point.x, results[ri].point.y, results[ri].point.z,
                        results[ri].point.x, results[ri].point.y, results[ri].point.z};
                    const int inds[3] = {0, 1, 2};
                    a->collision->treeCallback(bodyHandle(a), bodyHandle(b), verts,
                                               sizeof(dFloat) * 3, 3, inds);
                } else if (b->collision->type == ShapeType::Tree && b->collision->treeCallback) {
                    const dFloat verts[9] = {
                        results[ri].point.x, results[ri].point.y, results[ri].point.z,
                        results[ri].point.x, results[ri].point.y, results[ri].point.z,
                        results[ri].point.x, results[ri].point.y, results[ri].point.z};
                    const int inds[3] = {0, 1, 2};
                    b->collision->treeCallback(bodyHandle(b), bodyHandle(a), verts,
                                               sizeof(dFloat) * 3, 3, inds);
                }
            }
            if (mat.end)
                mat.end(reinterpret_cast<const NewtonMaterial*>(&view));
            if (tracePairEnabled())
                tracePairLog("update %llu pair_end index=%zu contacts=%zu\n",
                             static_cast<unsigned long long>(updateId), pairIndex - 1,
                             results.size());
        }
        const auto collisionsEnd = std::chrono::steady_clock::now();
        traceStartupLog(
            updateId,
            "update %llu world=%p substep=%d/%d collisions_done elapsed_ms=%.3f tested_pairs=%zu contact_pairs=%zu contacts=%zu ccd_pairs=%llu ccd_samples=%llu ccd_refinements=%llu ccd_max_samples=%d\n",
            static_cast<unsigned long long>(updateId), static_cast<const void*>(worldHandle(w)),
            substepIndex + 1, substepCount,
            std::chrono::duration<double, std::milli>(collisionsEnd - stageStart).count(),
            testedPairs, contactPairs, contactCount,
            static_cast<unsigned long long>(w->ccdPairAttempts),
            static_cast<unsigned long long>(w->ccdSamples),
            static_cast<unsigned long long>(w->ccdRefinementSamples), w->ccdMaxSamplesUsed);
        stageStart = collisionsEnd;

        // Warm-start persistent contacts with last step's support and friction
        // impulses so iterative solving only needs to correct the delta.
        for (auto& solverContact : solverContacts)
            applyContactWarmStart(solverContact.contact);

        // Map Newton's solver model presets to sequential-impulse iteration counts.
        const int baseJointPasses = w->solverModel == 8 ? 4 : (w->solverModel == 1 ? 8 : 12);
        // Use extra iterations when joints are active so multi-link chains
        // converge cleanly without artificial stiffness.
        const int chainPasses = !multiLinkBodies.empty() ? 40 : baseJointPasses;
        const int jointPasses = std::max(baseJointPasses, chainPasses);
        const int freeContactPasses = w->solverModel == 8 ? 4 : (w->solverModel == 1 ? 6 : 8);
        // Solve contacts and joints together, alternating joint sweep order each
        // iteration for symmetric convergence along multi-link chains.
        for (int pass = 0; pass < jointPasses; pass++) {
            if ((pass & 1) == 0) {
                for (auto* j : w->joints)
                    if (pass < baseJointPasses || multiLinkBodies.count(j->child) ||
                        (j->parent && multiLinkBodies.count(j->parent)))
                        solveJoint(j, timestep, pass == 0);
            } else {
                for (auto it = w->joints.rbegin(); it != w->joints.rend(); ++it) {
                    JointImpl* j = *it;
                    if (pass < baseJointPasses || multiLinkBodies.count(j->child) ||
                        (j->parent && multiLinkBodies.count(j->parent)))
                        solveJoint(j, timestep, false);
                }
            }
            for (auto& solverContact : solverContacts) {
                const bool articulated = bodyParticipatesInJoint(solverContact.contact.bodyA) ||
                                         bodyParticipatesInJoint(solverContact.contact.bodyB);
                const bool chainContact = multiLinkBodies.count(solverContact.contact.bodyA) ||
                                          multiLinkBodies.count(solverContact.contact.bodyB);
                if ((pass < baseJointPasses && (articulated || pass < freeContactPasses)) ||
                    (pass >= baseJointPasses && chainContact))
                    solveContactConstraint(solverContact.material, solverContact.contact, timestep);
            }
        }

        // Commit final transforms from start poses using solver-corrected velocities.
        for (auto* b : predictedBodies) {
            if (!b || b->mass <= kEpsilon)
                continue;
            const auto ccdIt = ccdResolvedToi.find(b);
            if (ccdIt != ccdResolvedToi.end()) {
                // Advance CCD bodies from their TOI pose over the remaining (1 - toi) * dt.
                const dFloat remDt =
                    std::max<dFloat>(0, (static_cast<dFloat>(1) - ccdIt->second) * timestep);
                if (remDt > kEpsilon) {
                    const Vec3 comBefore = worldCenterOfMass(b);
                    rotateMatrix(b->matrix, b->omega, remDt);
                    const Vec3 comAfter = transformPoint(b->matrix, b->centreOfMass);
                    setBodyPosition(b,
                                    bodyPosition(b) + (comBefore - comAfter) + b->velocity * remDt);
                }
                continue;
            }
            const auto startIt = startMatrices.find(b);
            if (startIt == startMatrices.end())
                continue;
            b->matrix = startIt->second;
            const Vec3 startCom = worldCenterOfMass(b);
            rotateMatrix(b->matrix, b->omega, timestep);
            const Vec3 comAfterRotation = transformPoint(b->matrix, b->centreOfMass);
            setBodyPosition(b, bodyPosition(b) + (startCom - comAfterRotation) +
                                   b->velocity * timestep);
        }

        // Split positional stabilization: project geometric drift directly onto
        // transforms after the velocity solve without adding kinetic energy.
        const int positionPasses = w->solverModel == 8 ? 2 : (w->solverModel == 1 ? 4 : 6);
        for (int pass = 0; pass < positionPasses; pass++) {
            for (auto& solverContact : solverContacts) {
                // Skip positional contact push-out between two dynamic bodies in the
                // same joint island so permanently overlapping articulated loops
                // (e.g. soft-body pillow rings) do not fight joint projection.
                if (inSameJointIsland(solverContact.contact.bodyA, solverContact.contact.bodyB))
                    continue;
                projectJointedContactPosition(solverContact.contact, static_cast<dFloat>(0.55));
            }
            if ((pass & 1) == 0) {
                for (auto* j : w->joints)
                    projectJointPosition(j, static_cast<dFloat>(0.70));
            } else {
                for (auto it = w->joints.rbegin(); it != w->joints.rend(); ++it)
                    projectJointPosition(*it, static_cast<dFloat>(0.70));
            }
        }
        // Apply free-contact translation once per step, then finish with joint-only
        // sweeps so pivots stay exact after any contact separation.
        for (int pass = 0; pass < 3; pass++) {
            if ((pass & 1) == 0) {
                for (auto* j : w->joints)
                    projectJointPosition(j, static_cast<dFloat>(0.90));
            } else {
                for (auto it = w->joints.rbegin(); it != w->joints.rend(); ++it)
                    projectJointPosition(*it, static_cast<dFloat>(0.90));
            }
        }
        for (auto& solverContact : solverContacts)
            correctFreeContactPosition(solverContact.contact);

        // Keep jointed bodies awake while embedded in external obstacles, while
        // ignoring internal self-overlaps within the same articulated island.
        std::unordered_set<BodyImpl*> penetrationActiveBodies;
        for (const auto& solverContact : solverContacts) {
            const ContactImpl& contact = solverContact.contact;
            if (contact.disabled ||
                remainingContactPenetration(contact) <= static_cast<dFloat>(0.004))
                continue;
            if (inSameJointIsland(contact.bodyA, contact.bodyB))
                continue;
            if (contact.bodyA && contact.bodyA->mass > kEpsilon &&
                bodyParticipatesInJoint(contact.bodyA))
                penetrationActiveBodies.insert(contact.bodyA);
            if (contact.bodyB && contact.bodyB->mass > kEpsilon &&
                bodyParticipatesInJoint(contact.bodyB))
                penetrationActiveBodies.insert(contact.bodyB);
        }

        // Cache only low-speed resting contacts for next-step warm starting;
        // high-speed impact impulses are excluded so landings do not gain energy.
        std::vector<ContactWarmStartEntry> nextWarmStart;
        nextWarmStart.reserve(solverContacts.size());
        for (const auto& solverContact : solverContacts) {
            const ContactImpl& contact = solverContact.contact;
            if (contact.disabled || contact.accumulatedNormalImpulse <= kEpsilon)
                continue;
            if (contact.initialNormalVelocity < static_cast<dFloat>(-0.50))
                continue;
            nextWarmStart.push_back(makeContactWarmStartEntry(contact, timestep));
        }
        w->contactWarmStart.swap(nextWarmStart);

        // Require both velocity and net acceleration to fall below sleep thresholds
        // so pendulums at their apex and tipping bodies do not freeze mid-motion.
        constexpr dFloat kFreezeAccelScale = static_cast<dFloat>(2.4);
        const dFloat invStep =
            timestep > kEpsilon ? static_cast<dFloat>(1) / timestep : static_cast<dFloat>(0);
        const auto bodyBelowFreezeThreshold = [&](const BodyImpl* body) {
            if (length2(body->velocity) > body->freezeSpeed2 * kFreezeThresholdScale ||
                length2(body->omega) > body->freezeOmega2 * kFreezeThresholdScale)
                return false;
            const auto svIt = startVelocities.find(const_cast<BodyImpl*>(body));
            if (svIt != startVelocities.end() && invStep > 0) {
                const Vec3 linAccel = (body->velocity - svIt->second.first) * invStep;
                const Vec3 angAccel = (body->omega - svIt->second.second) * invStep;
                if (length2(linAccel) > body->freezeSpeed2 * kFreezeAccelScale ||
                    length2(angAccel) > body->freezeOmega2 * kFreezeAccelScale)
                    return false;
            }
            return true;
        };
        for (auto* b : w->bodies) {
            if (!b)
                continue;
            if (penetrationActiveBodies.find(b) != penetrationActiveBodies.end()) {
                if (!b->active) {
                    b->active = 1;
                    if (b->activationCallback)
                        b->activationCallback(bodyHandle(b), 1);
                }
                b->sleeping = 0;
                b->freezeCounter = 0;
            }
            if (b->mass > kEpsilon && b->active && !b->sleeping && b->autoFreeze &&
                multiLinkBodies.find(b) == multiLinkBodies.end()) {
                if (bodyBelowFreezeThreshold(b)) {
                    if (++b->freezeCounter >= std::max(1, b->freezeFrames)) {
                        b->sleeping = 1;
                        b->equilibriumForce = b->force;
                        b->equilibriumTorque = b->torque;
                        b->velocity = {};
                        b->omega = {};
                        b->active = 0;
                        if (b->activationCallback)
                            b->activationCallback(bodyHandle(b), 0);
                    }
                } else
                    b->freezeCounter = 0;
            }
            // Only invoke transform callbacks for bodies updated during this step.
            bool transformChanged = false;
            const auto startItForCallback = startMatrices.find(b);
            if (startItForCallback != startMatrices.end()) {
                for (int mi = 0; mi < 16; mi++)
                    if (std::abs(startItForCallback->second.m[mi] - b->matrix.m[mi]) >
                        static_cast<dFloat>(1.0e-7)) {
                        transformChanged = true;
                        break;
                    }
            }
            if (b->transformCallback && b->mass > kEpsilon &&
                (predictedBodies.find(b) != predictedBodies.end() || transformChanged))
                b->transformCallback(bodyHandle(b), b->matrix.m.data());
        }
        // Freeze connected joint islands atomically once every member has settled.
        for (const auto& group : jointIslands) {
            if (group.size() < 2)
                continue;
            bool canSleep = true;
            for (BodyImpl* b : group) {
                if (!b->active || !b->autoFreeze ||
                    penetrationActiveBodies.find(b) != penetrationActiveBodies.end()) {
                    canSleep = false;
                    continue;
                }
                if (bodyBelowFreezeThreshold(b))
                    ++b->freezeCounter;
                else {
                    b->freezeCounter = 0;
                    canSleep = false;
                }
                if (b->freezeCounter < std::max(1, b->freezeFrames))
                    canSleep = false;
            }
            if (canSleep)
                for (BodyImpl* b : group) {
                    b->sleeping = 1;
                    b->equilibriumForce = b->force;
                    b->equilibriumTorque = b->torque;
                    b->velocity = {};
                    b->omega = {};
                    b->active = 0;
                    if (b->activationCallback)
                        b->activationCallback(bodyHandle(b), 0);
                }
        }
        for (BodyImpl* b : w->bodies)
            if (b) {
                b->force = {};
                b->torque = {};
                b->linearViscosity = b->angularViscosity = 0;
            }
        const auto updateEnd = std::chrono::steady_clock::now();
        traceStartupLog(updateId,
                        "update %llu world=%p substep=%d/%d finalization_ms=%.3f total_ms=%.3f\n",
                        static_cast<unsigned long long>(updateId),
                        static_cast<const void*>(worldHandle(w)), substepIndex + 1, substepCount,
                        std::chrono::duration<double, std::milli>(updateEnd - stageStart).count(),
                        std::chrono::duration<double, std::milli>(updateEnd - updateStart).count());
    }
}

void NewtonSetPlatformArchitecture(const NewtonWorld* world, int mode) {
    if (auto* w = worldOf(world)) {
        // Retain the requested architecture mode for API parity.
        w->platformArchitecture = (mode == 0) ? 0 : 1;
    }
}

void NewtonSetSolverModel(const NewtonWorld* world, int model) {
    if (auto* w = worldOf(world))
        w->solverModel = (model > 0) ? model : 0;
}

void NewtonSetFrictionModel(const NewtonWorld* world, int model) {
    if (auto* w = worldOf(world))
        w->frictionModel = model;
}

dFloat NewtonGetTimeStep(const NewtonWorld* world) {
    auto* w = worldOf(world);
    return w ? w->timestep : 0;
}

void NewtonSetMinimumFrameRate(const NewtonWorld* world, dFloat rate) {
    if (auto* w = worldOf(world)) {
        // Clamp frequency to Newton 1.53's supported [60 Hz, 1000 Hz] range.
        if (rate < static_cast<dFloat>(59.999996)) {
            w->minimumFrameRate = static_cast<dFloat>(1) / static_cast<dFloat>(59.999996);
            return;
        }
        if (rate > static_cast<dFloat>(999.99994))
            rate = static_cast<dFloat>(999.99994);
        w->minimumFrameRate = static_cast<dFloat>(1) / rate;
    }
}

void NewtonSetBodyLeaveWorldEvent(const NewtonWorld* world, NewtonBodyLeaveWorld callback) {
    if (auto* w = worldOf(world))
        w->leaveWorld = callback;
}

void NewtonSetWorldSize(const NewtonWorld* world, const dFloat* minPoint, const dFloat* maxPoint) {
    if (auto* w = worldOf(world)) {
        w->worldMin = load3(minPoint);
        w->worldMax = load3(maxPoint);
    }
}

void NewtonWorldFreezeBody(const NewtonWorld* world, const NewtonBody* body) {
    auto* b = bodyOf(body);
    if (!b || b->world != worldOf(world) || !b->active)
        return;
    // Remove active-world membership without altering equilibrium state or velocity.
    b->active = 0;
    if (b->activationCallback)
        b->activationCallback(bodyHandle(b), 0);
}

void NewtonWorldUnfreezeBody(const NewtonWorld* world, const NewtonBody* body) {
    auto* b = bodyOf(body);
    if (!b || b->world != worldOf(world) || b->active)
        return;
    // Restore active-world membership while leaving equilibrium state intact.
    b->active = 1;
    if (b->activationCallback)
        b->activationCallback(bodyHandle(b), 1);
}

void NewtonWorldForEachBodyDo(const NewtonWorld* world, NewtonBodyIterator callback) {
    auto* w = worldOf(world);
    if (!w || !callback)
        return;
    const auto bodies = w->bodies;
    for (auto* b : bodies)
        if (b)
            callback(bodyHandle(b));
}

void NewtonWorldForEachBodyInAABBDo(const NewtonWorld* world, const dFloat* p0, const dFloat* p1,
                                    NewtonBodyIterator callback) {
    auto* w = worldOf(world);
    if (!w || !callback || !p0 || !p1)
        return;
    const Vec3 queryLo = load3(p0), queryHi = load3(p1);
    const auto bodies = w->bodies;
    for (auto* b : bodies)
        if (b) {
            Vec3 lo, hi;
            if (!bodyAabb(b, lo, hi))
                continue;
            if (hi.x >= queryLo.x && hi.y >= queryLo.y && hi.z >= queryLo.z && lo.x <= queryHi.x &&
                lo.y <= queryHi.y && lo.z <= queryHi.z)
                callback(bodyHandle(b));
        }
}

void NewtonWorldSetUserData(const NewtonWorld* world, void* userData) {
    if (auto* w = worldOf(world))
        w->userData = userData;
}

void* NewtonWorldGetUserData(const NewtonWorld* world) {
    auto* w = worldOf(world);
    return w ? w->userData : nullptr;
}

int NewtonWorldGetVersion(const NewtonWorld*) {
    return 153;
}

void NewtonWorldRayCast(const NewtonWorld* world, const dFloat* p0, const dFloat* p1,
                        NewtonWorldRayFilterCallback filter, void* userData,
                        NewtonWorldRayPrefilterCallback prefilter) {
    WorldImpl* w = worldOf(world);
    if (!w || !p0 || !p1 || !filter)
        return;
    const Vec3 a = load3(p0), b = load3(p1);
    std::vector<RayHit> hits;
    for (auto* body : w->bodies) {
        if (!body || !body->collision)
            continue;
        if (prefilter &&
            prefilter(bodyHandle(body), collisionHandle(body->collision), userData) == 0)
            continue;
        // Reject bodies whose AABB does not intersect the ray segment.
        Vec3 bodyMin{std::numeric_limits<dFloat>::max(), std::numeric_limits<dFloat>::max(),
                     std::numeric_limits<dFloat>::max()};
        Vec3 bodyMax{-std::numeric_limits<dFloat>::max(), -std::numeric_limits<dFloat>::max(),
                     -std::numeric_limits<dFloat>::max()};
        if (!bodyAabb(body, bodyMin, bodyMax) || !segmentIntersectsAabb(a, b, bodyMin, bodyMax))
            continue;
        rayCollision(body->collision, shapeMatrix(body, body->collision), a, b, hits, body);
    }
    std::stable_sort(hits.begin(), hits.end(),
                     [](const RayHit& a, const RayHit& b) { return a.t < b.t; });
    dFloat clip = 1;
    for (const auto& hit : hits) {
        if (hit.t > clip + kEpsilon)
            continue;
        const dFloat next =
            filter(bodyHandle(hit.body), &hit.normal.x, hit.attribute, userData, hit.t);
        if (next <= 0)
            break;
        if (next < clip)
            clip = next;
    }
}

int NewtonMaterialGetDefaultGroupID(const NewtonWorld*) {
    return 0;
}

int NewtonMaterialCreateGroupID(const NewtonWorld* world) {
    auto* w = worldOf(world);
    return w ? w->nextMaterialId++ : 0;
}

void NewtonMaterialDestroyAllGroupID(const NewtonWorld* world) {
    if (auto* w = worldOf(world)) {
        w->materialPairs.clear();
        (void)materialPair(w, 0, 0);
        w->nextMaterialId = 1;
    }
}

void NewtonMaterialSetDefaultSoftness(const NewtonWorld* world, int id0, int id1, dFloat value) {
    if (auto* w = worldOf(world))
        materialPair(w, id0, id1).softness =
            materialClamp(value, static_cast<dFloat>(0.01), static_cast<dFloat>(1));
}

void NewtonMaterialSetDefaultElasticity(const NewtonWorld* world, int id0, int id1, dFloat value) {
    if (auto* w = worldOf(world))
        materialPair(w, id0, id1).elasticity =
            materialClamp(value, static_cast<dFloat>(0.01), static_cast<dFloat>(2));
}

void NewtonMaterialSetDefaultCollidable(const NewtonWorld* world, int id0, int id1, int state) {
    if (auto* w = worldOf(world))
        materialPair(w, id0, id1).collidable = state != 0;
}

void NewtonMaterialSetContinuousCollisionMode(const NewtonWorld* world, int id0, int id1,
                                              int state) {
    if (auto* w = worldOf(world))
        materialPair(w, id0, id1).continuous = state != 0;
}

void NewtonMaterialSetDefaultFriction(const NewtonWorld* world, int id0, int id1, dFloat s,
                                      dFloat k) {
    if (auto* w = worldOf(world)) {
        auto& p = materialPair(w, id0, id1);
        s = legacyAbsolute(s);
        k = legacyAbsolute(k);
        // Near-zero static friction disables both tangent friction axes without
        // clearing stored coefficients; otherwise clamp to [0.01, 2.0] with static >= kinetic.
        if (!(s >= static_cast<dFloat>(0.01))) {
            p.frictionEnabled[0] = p.frictionEnabled[1] = false;
            return;
        }
        p.kineticFriction = materialClamp(k, static_cast<dFloat>(0.01), static_cast<dFloat>(2));
        p.staticFriction = std::max(
            materialClamp(s, static_cast<dFloat>(0.01), static_cast<dFloat>(2)), p.kineticFriction);
    }
}

void NewtonMaterialSetCollisionCallback(const NewtonWorld* world, int id0, int id1, void* userData,
                                        NewtonContactBegin begin, NewtonContactProcess process,
                                        NewtonContactEnd end) {
    if (auto* w = worldOf(world)) {
        auto& p = materialPair(w, id0, id1);
        p.userData = userData;
        p.begin = begin;
        p.process = process;
        p.end = end;
    }
}

void* NewtonMaterialGetUserData(const NewtonWorld* world, int id0, int id1) {
    auto* w = worldOf(world);
    if (!w)
        return nullptr;
    return materialPair(w, id0, id1).userData;
}

void NewtonMaterialDisableContact(const NewtonMaterial* material) {
    if (auto* m = materialOf(material))
        m->disabled = true;
}

dFloat NewtonMaterialGetCurrentTimestep(const NewtonMaterial* material) {
    auto* m = materialOf(material);
    return m ? m->timestep : 0;
}

void* NewtonMaterialGetMaterialPairUserData(const NewtonMaterial* material) {
    auto* m = materialOf(material);
    return m && m->pair ? m->pair->userData : nullptr;
}

unsigned NewtonMaterialGetContactFaceAttribute(const NewtonMaterial* material) {
    auto* m = materialOf(material);
    return m && m->contact ? static_cast<unsigned>(m->contact->collisionId) : 0;
}

unsigned NewtonMaterialGetBodyCollisionID(const NewtonMaterial*, const NewtonBody*) {
    return 0;
}

dFloat NewtonMaterialGetContactNormalSpeed(const NewtonMaterial* material,
                                           const NewtonContact* contact) {
    auto* m = materialOf(material);
    auto* c = contact ? contactOf(contact) : (m ? m->contact : nullptr);
    return c ? c->normalSpeed : 0;
}

void NewtonMaterialGetContactForce(const NewtonMaterial* material, dFloat* force) {
    auto* m = materialOf(material);
    if (force)
        store3(force, m && m->contact ? m->contact->force : Vec3{});
}

void NewtonMaterialGetContactPositionAndNormal(const NewtonMaterial* material, dFloat* posit,
                                               dFloat* normal) {
    auto* m = materialOf(material);
    if (posit)
        store3(posit, m && m->contact ? m->contact->point : Vec3{});
    if (normal)
        store3(normal, m && m->contact ? m->contact->normal : Vec3{0, 1, 0});
}

dFloat NewtonMaterialGetContactTangentSpeed(const NewtonMaterial* material,
                                            const NewtonContact* contact, int index) {
    auto* m = materialOf(material);
    auto* c = contact ? contactOf(contact) : (m ? m->contact : nullptr);
    return c && index >= 0 && index < 2 ? c->tangentSpeed[index] : 0;
}

NewtonCollision* NewtonCreateNull(const NewtonWorld* world) {
    return collisionHandle(newCollision(worldOf(world), ShapeType::Null, nullptr));
}

NewtonCollision* NewtonCreateSphere(const NewtonWorld* world, dFloat rx, dFloat ry, dFloat rz,
                                    const dFloat* offset) {
    auto* c = newCollision(worldOf(world), ShapeType::Sphere, offset);
    if (c)
        c->size = {std::abs(rx), std::abs(ry), std::abs(rz)};
    return collisionHandle(c);
}

NewtonCollision* NewtonCreateBox(const NewtonWorld* world, dFloat dx, dFloat dy, dFloat dz,
                                 const dFloat* offset) {
    auto* c = newCollision(worldOf(world), ShapeType::Box, offset);
    if (c)
        c->size = {std::abs(dx), std::abs(dy), std::abs(dz)};
    return collisionHandle(c);
}

NewtonCollision* NewtonCreateCapsule(const NewtonWorld* world, dFloat radius, dFloat height,
                                     const dFloat* offset) {
    auto* c = newCollision(worldOf(world), ShapeType::Capsule, offset);
    if (c)
        c->size = {std::abs(radius), std::abs(height), std::abs(radius)};
    return collisionHandle(c);
}

NewtonCollision* NewtonCreateCylinder(const NewtonWorld* world, dFloat radius, dFloat height,
                                      const dFloat* offset) {
    auto* c = newCollision(worldOf(world), ShapeType::Cylinder, offset);
    if (c)
        c->size = {std::abs(radius), std::abs(height), std::abs(radius)};
    return collisionHandle(c);
}

extern "C++" {
namespace {
struct InertiaLeaf {
    dFloat volume = 0;
    Vec3 center{};
    Vec3 inertia{};
    Matrix transform{};
};
static dFloat primitiveVolumeForInertia(const CollisionImpl* c) {
    if (!c)
        return 0;
    const dFloat x = std::abs(c->size.x), y = std::abs(c->size.y), z = std::abs(c->size.z);
    switch (c->type) {
    case ShapeType::Sphere:
        return static_cast<dFloat>(4.0 / 3.0) * kPi * x * y * z;
    case ShapeType::Box:
        return x * y * z;
    case ShapeType::Cylinder:
        return kPi * x * x * y;
    case ShapeType::Capsule:
        return kPi * x * x * std::max<dFloat>(0, y - 2 * x) +
               static_cast<dFloat>(4.0 / 3.0) * kPi * x * x * x;
    default:
        return 0;
    }
}

static Vec3 primitiveInertiaPerMass(const CollisionImpl* c) {
    if (!c)
        return {};
    const dFloat x = std::abs(c->size.x), y = std::abs(c->size.y), z = std::abs(c->size.z);
    switch (c->type) {
    case ShapeType::Box:
        return {(y * y + z * z) / 12.0f, (x * x + z * z) / 12.0f, (x * x + y * y) / 12.0f};
    case ShapeType::Sphere:
        return {(y * y + z * z) / 5.0f, (x * x + z * z) / 5.0f, (x * x + y * y) / 5.0f};
    case ShapeType::Cylinder: {
        const dFloat axial = x * x / 2.0f;
        const dFloat transverse = x * x / 4.0f + y * y / 12.0f;
        return {axial, transverse, transverse};
    }
    case ShapeType::Capsule: {
        // Solid capsule = cylinder plus two hemispheres. Use mass/volume
        // weighting and parallel-axis terms for the transverse inertia.
        const dFloat r = x, cylLen = std::max<dFloat>(0, y - 2 * x);
        const dFloat vc = kPi * r * r * cylLen,
                     vs = static_cast<dFloat>(4.0 / 3.0) * kPi * r * r * r;
        const dFloat total = vc + vs;
        if (total <= kEpsilon)
            return {};
        const dFloat ixC = r * r / 4.0f + cylLen * cylLen / 12.0f;
        const dFloat iyC = r * r / 2.0f;
        const dFloat mHalf = vs * 0.5f;
        const dFloat hemisphereCentroid = static_cast<dFloat>(3.0 / 8.0) * r;
        const dFloat hemisphereIxAtEquator = static_cast<dFloat>(2.0 / 5.0) * mHalf * r * r;
        const dFloat hemisphereIxAtCentroid =
            hemisphereIxAtEquator - mHalf * hemisphereCentroid * hemisphereCentroid;
        const dFloat d = cylLen * 0.5f + hemisphereCentroid;
        const dFloat transverse = (vc * ixC + 2 * (hemisphereIxAtCentroid + mHalf * d * d)) / total;
        const dFloat axial = (vc * iyC + vs * static_cast<dFloat>(2.0 / 5.0) * r * r) / total;
        return {axial, transverse, transverse};
    }
    default:
        return {};
    }
}

static void collectInertiaLeaves(const CollisionImpl* c, const Matrix& transform,
                                 std::vector<InertiaLeaf>& leaves) {
    if (!c)
        return;
    if (c->type == ShapeType::Compound) {
        for (const CollisionImpl* child : c->children)
            collectInertiaLeaves(child, multiply(transform, child->offset), leaves);
        return;
    }
    const dFloat volume = primitiveVolumeForInertia(c);
    if (volume <= kEpsilon)
        return;
    const Vec3 localI = primitiveInertiaPerMass(c);
    const dFloat r00 = transform.m[0], r10 = transform.m[1], r20 = transform.m[2];
    const dFloat r01 = transform.m[4], r11 = transform.m[5], r21 = transform.m[6];
    const dFloat r02 = transform.m[8], r12 = transform.m[9], r22 = transform.m[10];
    const Vec3 rotatedI{r00 * r00 * localI.x + r01 * r01 * localI.y + r02 * r02 * localI.z,
                        r10 * r10 * localI.x + r11 * r11 * localI.y + r12 * r12 * localI.z,
                        r20 * r20 * localI.x + r21 * r21 * localI.y + r22 * r22 * localI.z};
    leaves.push_back(
        {volume, Vec3{transform.m[12], transform.m[13], transform.m[14]}, rotatedI, transform});
}
}  // namespace
}  // extern "C++"
void NewtonConvexCollisionCalculateInertialMatrix(const NewtonCollision* convexCollision,
                                                  dFloat* inertia, dFloat* origin) {
    const auto* c = collisionOf(convexCollision);
    std::vector<InertiaLeaf> leaves;
    if (c)
        collectInertiaLeaves(c, c->offset, leaves);
    dFloat totalVolume = 0;
    Vec3 weightedCenter{};
    for (const auto& leaf : leaves) {
        totalVolume += leaf.volume;
        weightedCenter += leaf.center * leaf.volume;
    }
    const Vec3 center =
        totalVolume > kEpsilon
            ? weightedCenter / totalVolume
            : Vec3{c ? c->offset.m[12] : 0, c ? c->offset.m[13] : 0, c ? c->offset.m[14] : 0};
    Vec3 totalInertia{};
    if (totalVolume > kEpsilon) {
        for (const auto& leaf : leaves) {
            const Vec3 d = leaf.center - center;
            totalInertia.x += leaf.volume * (leaf.inertia.x + d.y * d.y + d.z * d.z);
            totalInertia.y += leaf.volume * (leaf.inertia.y + d.x * d.x + d.z * d.z);
            totalInertia.z += leaf.volume * (leaf.inertia.z + d.x * d.x + d.y * d.y);
        }
        totalInertia = totalInertia / totalVolume;
    }
    if (inertia)
        store3(inertia, totalInertia);
    if (origin)
        store3(origin, center);
}

void NewtonReleaseCollision(const NewtonWorld*, const NewtonCollision* collision) {
    releaseCollisionImpl(collisionOf(collision));
}

NewtonCollision* NewtonCreateCompoundCollision(const NewtonWorld* world, int count,
                                               NewtonCollision* const array[]) {
    auto* c = newCollision(worldOf(world), ShapeType::Compound, nullptr);
    if (!c)
        return nullptr;
    if (array && count > 0)
        for (int i = 0; i < count; i++) {
            auto* child = collisionOf(array[i]);
            if (child) {
                retainCollision(child);
                c->children.push_back(child);
            }
        }
    return collisionHandle(c);
}

NewtonCollision* NewtonCreateTreeCollision(const NewtonWorld* world,
                                           NewtonTreeCollisionCallback callback) {
    auto* c = newCollision(worldOf(world), ShapeType::Tree, nullptr);
    if (c)
        c->treeCallback = callback;
    return collisionHandle(c);
}

void NewtonTreeCollisionBeginBuild(const NewtonCollision* tree) {
    auto* c = collisionOf(tree);
    if (c && c->type == ShapeType::Tree) {
        static std::uint64_t buildSequence = 0;
        c->treeBuildId = ++buildSequence;
        c->triangles.clear();
        c->treeTriangleOrder.clear();
        c->treeBvhNodes.clear();
        c->treeBoundsValid = false;
        c->building = true;
        traceStartupEventLog(c->treeBuildId, "tree_begin_build id=%llu collision=%p\n",
                             static_cast<unsigned long long>(c->treeBuildId),
                             static_cast<const void*>(tree));
    }
}

void NewtonTreeCollisionAddFace(const NewtonCollision* tree, int vertexCount,
                                const dFloat* vertices, int strideInBytes, int faceAttribute) {
    auto* c = collisionOf(tree);
    if (!c || c->type != ShapeType::Tree || !vertices || vertexCount < 3)
        return;
    const auto* data = reinterpret_cast<const unsigned char*>(vertices);
    const int stride = (strideInBytes > 0 ? strideInBytes : static_cast<int>(sizeof(dFloat) * 3));
    const auto readVertex = [data, stride](int index) {
        const auto* p = reinterpret_cast<const dFloat*>(
            data + static_cast<std::size_t>(index) * static_cast<std::size_t>(stride));
        return Vec3{p[0], p[1], p[2]};
    };
    const Vec3 v0 = readVertex(0);
    for (int i = 1; i + 1 < vertexCount; i++)
        c->triangles.push_back({v0, readVertex(i), readVertex(i + 1), faceAttribute});
    // Invalidate an existing BVH once if new faces are appended after EndBuild.
    if (!c->building) {
        c->treeBvhNodes.clear();
        c->treeTriangleOrder.clear();
    }
    c->treeBoundsValid = false;
    c->building = true;
    if (c->triangles.size() % 100000 == 0 && c->treeBuildId != 0)
        traceStartupEventLog(c->treeBuildId,
                             "tree_add_face progress id=%llu collision=%p triangles=%zu\n",
                             static_cast<unsigned long long>(c->treeBuildId),
                             static_cast<const void*>(tree), c->triangles.size());
}

void NewtonTreeCollisionEndBuild(const NewtonCollision* tree, int optimize) {
    auto* c = collisionOf(tree);
    if (c && c->type == ShapeType::Tree) {
        if (c->treeBuildId == 0) {
            static std::uint64_t buildSequence = 0;
            c->treeBuildId = ++buildSequence;
        }
        const std::uint64_t buildId = c->treeBuildId;
        const auto buildStart = std::chrono::steady_clock::now();
        traceStartupEventLog(
            buildId, "tree_end_build begin id=%llu collision=%p triangles=%zu optimize=%d\n",
            static_cast<unsigned long long>(buildId), static_cast<const void*>(tree),
            c->triangles.size(), optimize);
        c->building = false;
        c->treeOptimized = optimize != 0;
        buildTreeBvh(c);
        traceStartupEventLog(
            buildId,
            "tree_end_build complete id=%llu collision=%p triangles=%zu nodes=%zu elapsed_ms=%.3f\n",
            static_cast<unsigned long long>(buildId), static_cast<const void*>(tree),
            c->triangles.size(), c->treeBvhNodes.size(),
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - buildStart)
                .count());
    }
}

int NewtonCollisionCollide(const NewtonWorld*, int maxSize, const NewtonCollision* ca,
                           const dFloat* ma, const NewtonCollision* cb, const dFloat* mb,
                           dFloat* contacts, dFloat* normals, dFloat* penetration) {
    if (maxSize <= 0 || !ca || !cb || !ma || !mb)
        return 0;
    std::vector<CollisionResult> results;
    const CollisionImpl* a = collisionOf(ca);
    const CollisionImpl* b = collisionOf(cb);
    // Compose each shape's local offset matrix with the supplied world transform
    // so collision queries match rigid-body placement.
    const Matrix worldA = multiply(Matrix(ma), a->offset);
    const Matrix worldB = multiply(Matrix(mb), b->offset);
    collectCollisionContacts(a, worldA, b, worldB, results, static_cast<std::size_t>(maxSize));
    // Return deepest contacts first; each contact/normal occupies 3 dFloat values.
    std::stable_sort(results.begin(), results.end(),
                     [](const CollisionResult& a, const CollisionResult& b) {
                         return a.penetration > b.penetration;
                     });
    const int count = static_cast<int>(results.size());
    for (int i = 0; i < count; i++) {
        if (contacts)
            store3(contacts + static_cast<std::size_t>(i) * 3,
                   results[static_cast<std::size_t>(i)].point);
        if (normals) {
            // NewtonCollisionCollide returns normals pointing B -> A (the
            // separation direction for shape A), opposite to internal A -> B contacts.
            store3(normals + static_cast<std::size_t>(i) * 3,
                   results[static_cast<std::size_t>(i)].normal * -1.0f);
        }
        if (penetration)
            penetration[i] = results[static_cast<std::size_t>(i)].penetration;
    }
    return count;
}

NewtonBody* NewtonCreateBody(const NewtonWorld* world, const NewtonCollision* collision) {
    auto* w = worldOf(world);
    auto* c = collisionOf(collision);
    if (!w || !c)
        return nullptr;
    auto* b = new (std::nothrow) BodyImpl();
    if (!b)
        return nullptr;
    b->world = w;
    b->collision = c;
    b->id = w->nextBodyId++;
    retainCollision(c);
    w->bodies.push_back(b);
    return bodyHandle(b);
}

static void unregisterJointAttachments(const JointImpl* j);
void NewtonDestroyBody(const NewtonWorld* world, const NewtonBody* body) {
    auto* w = worldOf(world);
    auto* b = bodyOf(body);
    if (!w || !b || b->world != w)
        return;
    if (b->destructorCallback)
        b->destructorCallback(bodyHandle(b));
    for (auto it = w->joints.begin(); it != w->joints.end();) {
        if ((*it)->child == b || (*it)->parent == b) {
            auto* j = *it;
            if (j->destructor)
                j->destructor(jointHandle(j));
            unregisterJointAttachments(j);
            delete j;
            it = w->joints.erase(it);
        } else
            ++it;
    }
    auto it = std::find(w->bodies.begin(), w->bodies.end(), b);
    if (it != w->bodies.end())
        w->bodies.erase(it);
    CollisionImpl* c = b->collision;
    delete b;
    releaseCollisionImpl(c);
}

void NewtonBodyAddForce(const NewtonBody* body, const dFloat* force) {
    auto* b = bodyOf(body);
    if (!b || !force || b->mass <= kEpsilon)
        return;
    // Force accumulation does not wake the body or reset auto-freeze history
    // (gravity is applied here every step from the force callback).
    b->force += load3(force);
}

void NewtonBodyAddTorque(const NewtonBody* body, const dFloat* torque) {
    auto* b = bodyOf(body);
    if (!b || !torque || b->mass <= kEpsilon)
        return;
    // Torque accumulation does not alter activation or sleep state.
    b->torque += load3(torque);
}

void NewtonBodySetMatrix(const NewtonBody* body, const dFloat* matrix) {
    auto* b = bodyOf(body);
    if (!b || !matrix)
        return;
    // Orthonormalize the transform and update the cached AABB without firing
    // the transform callback or changing activation state.
    b->matrix = orthonormalizedMatrix(matrix);
}

void NewtonBodySetMassMatrix(const NewtonBody* body, dFloat mass, dFloat ixx, dFloat iyy,
                             dFloat izz) {
    auto* b = bodyOf(body);
    if (!b)
        return;
    mass = legacyAbsolute(mass);
    ixx = legacyAbsolute(ixx);
    iyy = legacyAbsolute(iyy);
    izz = legacyAbsolute(izz);
    // Masses below 0.001 are treated as static (infinite mass). Store both the
    // caller-visible mass/inertia and the solver's bounded inertia values.
    constexpr dFloat kLegacyStaticMassBoundary = static_cast<dFloat>(0.001);
    constexpr dFloat kLegacyStaticMassSentinel = static_cast<dFloat>(1.5e15);
    b->massStaticSentinel = !(mass >= kLegacyStaticMassBoundary);
    b->publicMass = b->massStaticSentinel ? kLegacyStaticMassSentinel : mass;
    b->publicInertia[0] = ixx;
    b->publicInertia[1] = iyy;
    b->publicInertia[2] = izz;
    if (b->massStaticSentinel) {
        // Newton 1.53 exposes static bodies with a large sentinel mass/inertia.
        b->publicInertia[0] = b->publicInertia[1] = b->publicInertia[2] = kLegacyStaticMassSentinel;
        b->mass = 0;
        b->inertia[0] = b->inertia[1] = b->inertia[2] = 0;
    } else {
        b->mass = mass;
        // Clamp solver inertia relative to mass while leaving public getters raw.
        const dFloat floor = std::max<dFloat>(mass * static_cast<dFloat>(0.01), kEpsilon);
        const dFloat ceiling = mass * static_cast<dFloat>(100);
        b->inertia[0] = std::max(floor, std::min(ceiling, ixx));
        b->inertia[1] = std::max(floor, std::min(ceiling, iyy));
        b->inertia[2] = std::max(floor, std::min(ceiling, izz));
        b->active = 1;
        b->sleeping = 0;
    }
}

void NewtonBodySetMaterialGroupID(const NewtonBody* body, int id) {
    if (auto* b = bodyOf(body))
        b->materialId = id;
}

void NewtonBodySetContinuousCollisionMode(const NewtonBody* body, unsigned state) {
    if (auto* b = bodyOf(body))
        b->continuousCollision = state;
}

void NewtonBodySetJointRecursiveCollision(const NewtonBody* body, unsigned state) {
    if (auto* b = bodyOf(body))
        b->jointRecursiveCollision = state != 0;
}

void NewtonBodySetOmega(const NewtonBody* body, const dFloat* omega) {
    // Update angular velocity and clear equilibrium without changing active state.
    if (auto* b = bodyOf(body))
        if (omega) {
            b->omega = load3(omega);
            b->sleeping = 0;
        }
}

void NewtonBodySetVelocity(const NewtonBody* body, const dFloat* velocity) {
    // Update linear velocity and clear equilibrium without changing active state.
    if (auto* b = bodyOf(body))
        if (velocity) {
            b->velocity = load3(velocity);
            b->sleeping = 0;
        }
}

void NewtonBodySetForce(const NewtonBody* body, const dFloat* force) {
    if (auto* b = bodyOf(body))
        b->force = load3(force);
}

void NewtonBodySetTorque(const NewtonBody* body, const dFloat* torque) {
    if (auto* b = bodyOf(body))
        b->torque = load3(torque);
}

void NewtonBodySetCentreOfMass(const NewtonBody* body, const dFloat* com) {
    if (auto* b = bodyOf(body))
        b->centreOfMass = load3(com);
}

void NewtonBodySetLinearDamping(const NewtonBody* body, dFloat damping) {
    if (auto* b = bodyOf(body))
        b->linearDamping = unitDamping(damping);
}

void NewtonBodySetAngularDamping(const NewtonBody* body, const dFloat* damping) {
    if (auto* b = bodyOf(body))
        if (damping)
            for (int i = 0; i < 3; i++)
                b->angularDamping[i] = unitDamping(damping[i]);
}

void NewtonBodySetUserData(const NewtonBody* body, void* userData) {
    if (auto* b = bodyOf(body))
        b->userData = userData;
}

void NewtonBodyCoriolisForcesMode(const NewtonBody* body, int state) {
    if (auto* b = bodyOf(body))
        b->coriolisMode = state != 0;
}

void NewtonBodySetCollision(const NewtonBody* body, const NewtonCollision* collision) {
    auto* b = bodyOf(body);
    auto* c = collisionOf(collision);
    if (!b || !c)
        return;
    retainCollision(c);
    auto* old = b->collision;
    b->collision = c;
    releaseCollisionImpl(old);
}

void NewtonBodySetAutoFreeze(const NewtonBody* body, int state) {
    if (auto* b = bodyOf(body))
        b->autoFreeze = state != 0;
}

void NewtonBodySetFreezeTreshold(const NewtonBody* body, dFloat speed2, dFloat omega2,
                                 int /*framesCount*/) {
    if (auto* b = bodyOf(body)) {
        // Store thresholds in Newton's internal units (1/10 of public getter values).
        b->freezeSpeed2 =
            materialClamp(speed2 * static_cast<dFloat>(0.1), static_cast<dFloat>(0.01),
                          std::numeric_limits<dFloat>::max());
        b->freezeOmega2 =
            materialClamp(omega2 * static_cast<dFloat>(0.1), static_cast<dFloat>(0.01),
                          std::numeric_limits<dFloat>::max());
        // Newton 1.53 ignores the framesCount parameter.
        b->freezeCounter = 0;
    }
}

void NewtonBodySetTransformCallback(const NewtonBody* body, NewtonSetTransform callback) {
    if (auto* b = bodyOf(body))
        b->transformCallback = callback;
}

void NewtonBodySetDestructorCallback(const NewtonBody* body, NewtonBodyDestructor callback) {
    if (auto* b = bodyOf(body))
        b->destructorCallback = callback;
}

void NewtonBodySetAutoactiveCallback(const NewtonBody* body, NewtonBodyActivationState callback) {
    if (auto* b = bodyOf(body))
        b->activationCallback = callback;
}

void NewtonBodySetForceAndTorqueCallback(const NewtonBody* body,
                                         NewtonApplyForceAndTorque callback) {
    if (auto* b = bodyOf(body))
        b->forceCallback = callback;
}

NewtonApplyForceAndTorque NewtonBodyGetForceAndTorqueCallback(const NewtonBody* body) {
    auto* b = bodyOf(body);
    return b ? b->forceCallback : nullptr;
}

void* NewtonBodyGetUserData(const NewtonBody* body) {
    auto* b = bodyOf(body);
    return b ? b->userData : nullptr;
}

NewtonWorld* NewtonBodyGetWorld(const NewtonBody* body) {
    auto* b = bodyOf(body);
    return b ? worldHandle(b->world) : nullptr;
}

NewtonCollision* NewtonBodyGetCollision(const NewtonBody* body) {
    auto* b = bodyOf(body);
    return b ? collisionHandle(b->collision) : nullptr;
}

int NewtonBodyGetMaterialGroupID(const NewtonBody* body) {
    auto* b = bodyOf(body);
    return b ? b->materialId : 0;
}

int NewtonBodyGetContinuousCollisionMode(const NewtonBody* body) {
    auto* b = bodyOf(body);
    return b ? static_cast<int>(b->continuousCollision) : 0;
}

int NewtonBodyGetJointRecursiveCollision(const NewtonBody* body) {
    auto* b = bodyOf(body);
    return b && b->jointRecursiveCollision ? 1 : 0;
}

void NewtonBodyGetMatrix(const NewtonBody* body, dFloat* matrix) {
    auto* b = bodyOf(body);
    if (b && matrix)
        std::copy(b->matrix.m.begin(), b->matrix.m.end(), matrix);
}

void NewtonBodyGetMassMatrix(const NewtonBody* body, dFloat* mass, dFloat* ixx, dFloat* iyy,
                             dFloat* izz) {
    const auto* b = bodyOf(body);
    const bool isStatic = !b || b->massStaticSentinel;
    if (mass)
        *mass = isStatic ? 0 : b->publicMass;
    if (ixx)
        *ixx = isStatic ? 0 : b->publicInertia[0];
    if (iyy)
        *iyy = isStatic ? 0 : b->publicInertia[1];
    if (izz)
        *izz = isStatic ? 0 : b->publicInertia[2];
}

void NewtonBodyGetInvMass(const NewtonBody* body, dFloat* mass, dFloat* ixx, dFloat* iyy,
                          dFloat* izz) {
    const auto* b = bodyOf(body);
    // Invert raw public mass/inertia with a 1e-8 epsilon to avoid division by zero.
    constexpr dFloat kMassEpsilon = static_cast<dFloat>(1.0e-8);
    const dFloat sentinel = static_cast<dFloat>(1.5e15);
    if (mass)
        *mass = static_cast<dFloat>(1) / ((b ? b->publicMass : sentinel) + kMassEpsilon);
    if (ixx)
        *ixx = static_cast<dFloat>(1) / ((b ? b->publicInertia[0] : sentinel) + kMassEpsilon);
    if (iyy)
        *iyy = static_cast<dFloat>(1) / ((b ? b->publicInertia[1] : sentinel) + kMassEpsilon);
    if (izz)
        *izz = static_cast<dFloat>(1) / ((b ? b->publicInertia[2] : sentinel) + kMassEpsilon);
}

void NewtonBodyGetOmega(const NewtonBody* body, dFloat* vector) {
    auto* b = bodyOf(body);
    if (vector)
        store3(vector, b ? b->omega : Vec3{});
}

void NewtonBodyGetVelocity(const NewtonBody* body, dFloat* vector) {
    auto* b = bodyOf(body);
    if (vector)
        store3(vector, b ? b->velocity : Vec3{});
}

void NewtonBodyGetForce(const NewtonBody* body, dFloat* vector) {
    auto* b = bodyOf(body);
    if (vector)
        store3(vector, b ? b->force : Vec3{});
}

void NewtonBodyGetTorque(const NewtonBody* body, dFloat* vector) {
    auto* b = bodyOf(body);
    if (vector)
        store3(vector, b ? b->torque : Vec3{});
}

void NewtonBodyGetCentreOfMass(const NewtonBody* body, dFloat* com) {
    auto* b = bodyOf(body);
    if (com)
        store3(com, b ? b->centreOfMass : Vec3{});
}

int NewtonBodyGetSleepingState(const NewtonBody* body) {
    const auto* b = bodyOf(body);
    // Newton 1.53 returns 1 when active and 0 when frozen/inactive.
    return b ? (b->active ? 1 : 0) : 0;
}

int NewtonBodyGetAutoFreeze(const NewtonBody* body) {
    auto* b = bodyOf(body);
    return b ? b->autoFreeze : 0;
}

dFloat NewtonBodyGetLinearDamping(const NewtonBody* body) {
    auto* b = bodyOf(body);
    return b ? b->linearDamping : 0;
}

void NewtonBodyGetAngularDamping(const NewtonBody* body, dFloat* vector) {
    auto* b = bodyOf(body);
    if (vector)
        for (int i = 0; i < 3; i++)
            vector[i] = b ? b->angularDamping[i] : 0;
}

void NewtonBodyGetAABB(const NewtonBody* body, dFloat* p0, dFloat* p1) {
    auto* b = bodyOf(body);
    if (!b)
        return;
    Vec3 lo, hi;
    if (!bodyAabb(b, lo, hi)) {
        lo = hi = bodyPosition(b);
    }
    if (p0)
        store3(p0, lo);
    if (p1)
        store3(p1, hi);
}

void NewtonBodyGetFreezeTreshold(const NewtonBody* body, dFloat* speed2, dFloat* omega2) {
    const auto* b = bodyOf(body);
    if (speed2)
        *speed2 = b ? b->freezeSpeed2 * static_cast<dFloat>(10) : 0;
    if (omega2)
        *omega2 = b ? b->freezeOmega2 * static_cast<dFloat>(10) : 0;
}

void NewtonBodyAddBuoyancyForce(const NewtonBody* body, dFloat density, dFloat linearViscosity,
                                dFloat angularViscosity, const dFloat* gravity,
                                NewtonGetBuoyancyPlane planeCallback, void* context) {
    auto* b = bodyOf(body);
    if (!b || b->mass <= kEpsilon || !planeCallback || !gravity || !b->collision || !b->active ||
        b->sleeping)
        return;
    dFloat matrix[16];
    std::copy(b->matrix.m.begin(), b->matrix.m.end(), matrix);
    dFloat plane[4] = {0, 1, 0, 0};
    if (!planeCallback(0, context, matrix, plane))
        return;
    const Vec3 rawNormal{plane[0], plane[1], plane[2]};
    const dFloat normalLength = length(rawNormal);
    if (normalLength <= kEpsilon)
        return;
    const Vec3 normal = rawNormal / normalLength;
    const dFloat planeD = plane[3] / normalLength;
    const Vec3 center = worldCenterOfMass(b);
    const dFloat signedDistance = dot(normal, center) + planeD;
    const dFloat halfDepth = supportRadius(b->collision, shapeMatrix(b, b->collision), normal);
    if (halfDepth <= kEpsilon)
        return;
    const dFloat submerged =
        std::max<dFloat>(0, std::min<dFloat>(1, (halfDepth - signedDistance) / (2 * halfDepth)));
    if (submerged <= 0)
        return;
    const dFloat volume = NewtonConvexCollisionCalculateVolume(collisionHandle(b->collision));
    const Vec3 g = load3(gravity);
    const Vec3 buoyant = g * (-std::max<dFloat>(0, density) * volume * submerged);
    b->force += buoyant;
    // The integration applies the drag implicitly. As an explicit force it overshoots on
    // light bodies and makes them spin faster with every step until they are lost.
    b->linearViscosity += std::max<dFloat>(0, linearViscosity);
    b->angularViscosity += std::max<dFloat>(0, angularViscosity);
    // Apply buoyancy at the submerged centroid to produce natural righting torque.
    const dFloat subCentreOffset = -halfDepth * static_cast<dFloat>(0.5) * (1 - submerged);
    b->torque += cross(normal * subCentreOffset, buoyant);
    b->sleeping = 0;
    b->freezeCounter = 0;
}

void NewtonBodyForEachPolygonDo(const NewtonBody* body, NewtonCollisionIterator callback) {
    auto* b = bodyOf(body);
    if (!b || !b->collision || !callback)
        return;
    const auto emit = [&](const Matrix& matrix, const std::vector<Vec3>& local, int faceId) {
        if (local.size() < 3)
            return;
        std::vector<dFloat> vertices(local.size() * 3);
        for (std::size_t i = 0; i < local.size(); ++i)
            store3(vertices.data() + i * 3, transformPoint(matrix, local[i]));
        callback(body, static_cast<int>(local.size()), vertices.data(), faceId);
    };
    std::function<void(const CollisionImpl*, const Matrix&)> recurse;
    recurse = [&](const CollisionImpl* c, const Matrix& m) {
        if (!c || c->type == ShapeType::Null)
            return;
        if (c->type == ShapeType::Tree) {
            for (const auto& t : c->triangles)
                emit(m, {t.a, t.b, t.c}, t.attribute);
            return;
        }
        if (c->type == ShapeType::Compound) {
            for (auto* child : c->children)
                if (child)
                    recurse(child, multiply(m, child->offset));
            return;
        }
        if (c->type == ShapeType::Box) {
            const Vec3 e = halfExtents(c);
            const Vec3 v[8] = {{-e.x, -e.y, -e.z}, {e.x, -e.y, -e.z}, {-e.x, e.y, -e.z},
                               {e.x, e.y, -e.z},   {-e.x, -e.y, e.z}, {e.x, -e.y, e.z},
                               {-e.x, e.y, e.z},   {e.x, e.y, e.z}};
            const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 2, 6, 4},
                                     {1, 5, 7, 3}, {0, 4, 5, 1}, {2, 3, 7, 6}};
            for (int f = 0; f < 6; f++)
                emit(m, {v[faces[f][0]], v[faces[f][1]], v[faces[f][2]], v[faces[f][3]]}, f);
            return;
        }
        constexpr int segments = 12;
        if (c->type == ShapeType::Sphere) {
            constexpr int stacks = 8;
            const dFloat rx = std::abs(c->size.x), ry = std::abs(c->size.y),
                         rz = std::abs(c->size.z);
            std::vector<std::vector<Vec3>> rings(stacks + 1, std::vector<Vec3>(segments));
            for (int i = 0; i <= stacks; i++) {
                const dFloat lat =
                    -kPi * static_cast<dFloat>(0.5) + kPi * static_cast<dFloat>(i) / stacks;
                for (int j = 0; j < segments; j++) {
                    const dFloat lon =
                        static_cast<dFloat>(2) * kPi * static_cast<dFloat>(j) / segments;
                    rings[i][j] = {rx * std::cos(lat) * std::cos(lon), ry * std::sin(lat),
                                   rz * std::cos(lat) * std::sin(lon)};
                }
            }
            int face = 0;
            for (int i = 0; i < stacks; i++)
                for (int j = 0; j < segments; j++) {
                    const int j1 = (j + 1) % segments;
                    if (i == 0)
                        emit(m, {rings[0][j], rings[1][j], rings[1][j1]}, face++);
                    else if (i == stacks - 1)
                        emit(m, {rings[i][j], rings[i + 1][j], rings[i][j1]}, face++);
                    else
                        emit(m, {rings[i][j], rings[i + 1][j], rings[i + 1][j1], rings[i][j1]},
                             face++);
                }
            return;
        }
        if (c->type == ShapeType::Cylinder) {
            const dFloat r = std::abs(c->size.x),
                         h = std::abs(c->size.y) * static_cast<dFloat>(0.5);
            std::vector<Vec3> negative, positive;
            negative.reserve(segments);
            positive.reserve(segments);
            for (int j = 0; j < segments; j++) {
                const dFloat a = static_cast<dFloat>(2) * kPi * j / segments;
                const dFloat y = r * std::cos(a), z = r * std::sin(a);
                negative.push_back({-h, y, z});
                positive.push_back({h, y, z});
            }
            for (int j = 0; j < segments; j++)
                emit(m,
                     {negative[j], negative[(j + 1) % segments], positive[(j + 1) % segments],
                      positive[j]},
                     j);
            emit(m, negative, segments);
            emit(m, positive, segments + 1);
            return;
        }
        if (c->type == ShapeType::Capsule) {
            const dFloat r = std::abs(c->size.x),
                         halfSegment = std::max<dFloat>(
                             0, std::abs(c->size.y) * static_cast<dFloat>(0.5) - r);
            constexpr int hemi = 4;
            std::vector<std::pair<dFloat, dFloat>> profile;
            profile.push_back({halfSegment + r, static_cast<dFloat>(0)});
            for (int k = 1; k <= hemi; k++) {
                const dFloat a = (kPi * static_cast<dFloat>(0.5)) * static_cast<dFloat>(k) / hemi;
                profile.push_back({halfSegment + r * std::cos(a), r * std::sin(a)});
            }
            if (halfSegment > kEpsilon)
                profile.push_back({-halfSegment, r});
            for (int k = hemi - 1; k >= 0; k--) {
                const dFloat a = (kPi * static_cast<dFloat>(0.5)) * static_cast<dFloat>(k) / hemi;
                profile.push_back({-halfSegment - r * std::cos(a), r * std::sin(a)});
            }
            std::vector<std::vector<Vec3>> rings(profile.size(), std::vector<Vec3>(segments));
            for (std::size_t i = 0; i < profile.size(); ++i)
                for (int j = 0; j < segments; j++) {
                    const dFloat a = static_cast<dFloat>(2) * kPi * j / segments;
                    rings[i][j] = {profile[i].first, profile[i].second * std::cos(a),
                                   profile[i].second * std::sin(a)};
                }
            int face = 0;
            for (std::size_t i = 0; i + 1 < rings.size(); ++i)
                for (int j = 0; j < segments; j++) {
                    const int j1 = (j + 1) % segments;
                    if (i == 0)
                        emit(m, {rings[i][j], rings[i + 1][j], rings[i + 1][j1]}, face++);
                    else if (i + 2 == rings.size())
                        emit(m, {rings[i][j], rings[i + 1][j], rings[i][j1]}, face++);
                    else
                        emit(m, {rings[i][j], rings[i + 1][j], rings[i + 1][j1], rings[i][j1]},
                             face++);
                }
        }
    };
    recurse(b->collision, shapeMatrix(b, b->collision));
}

void NewtonAddBodyImpulse(const NewtonBody* body, const dFloat* pointDeltaVeloc,
                          const dFloat* pointPosit) {
    auto* b = bodyOf(body);
    if (!b || !pointDeltaVeloc || b->mass <= kEpsilon)
        return;
    // Solve K * J = pointDeltaVeloc for the point impulse J, where
    // K = (1/m) * I + [r]x * I_world^-1 * [r]x^T is the effective inverse mass.
    if (!b->active) {
        b->active = 1;
        if (b->activationCallback)
            b->activationCallback(bodyHandle(b), 1);
    }
    b->sleeping = 0;
    const Vec3 dv = load3(pointDeltaVeloc);
    const Vec3 r = pointPosit ? (load3(pointPosit) - worldCenterOfMass(b)) : Vec3{};
    const dFloat invM = static_cast<dFloat>(1) / b->mass;
    const Vec3 basis[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    double K[3][3]{};
    for (int col = 0; col < 3; ++col) {
        const Vec3 v =
            basis[col] * invM + cross(inverseInertiaWorldRaw(b, cross(r, basis[col])), r);
        K[0][col] = v.x;
        K[1][col] = v.y;
        K[2][col] = v.z;
    }
    const double c00 = K[1][1] * K[2][2] - K[1][2] * K[2][1];
    const double c01 = K[1][2] * K[2][0] - K[1][0] * K[2][2];
    const double c02 = K[1][0] * K[2][1] - K[1][1] * K[2][0];
    const double det = K[0][0] * c00 + K[0][1] * c01 + K[0][2] * c02;
    Vec3 j{};
    if (std::abs(det) > 1.0e-12) {
        const double invDet = 1.0 / det;
        const double c10 = K[0][2] * K[2][1] - K[0][1] * K[2][2];
        const double c11 = K[0][0] * K[2][2] - K[0][2] * K[2][0];
        const double c12 = K[0][1] * K[2][0] - K[0][0] * K[2][1];
        const double c20 = K[0][1] * K[1][2] - K[0][2] * K[1][1];
        const double c21 = K[0][2] * K[1][0] - K[0][0] * K[1][2];
        const double c22 = K[0][0] * K[1][1] - K[0][1] * K[1][0];
        j.x = static_cast<dFloat>((c00 * dv.x + c10 * dv.y + c20 * dv.z) * invDet);
        j.y = static_cast<dFloat>((c01 * dv.x + c11 * dv.y + c21 * dv.z) * invDet);
        j.z = static_cast<dFloat>((c02 * dv.x + c12 * dv.y + c22 * dv.z) * invDet);
    } else {
        j = dv * b->mass;
    }
    b->velocity += j * invM;
    if (pointPosit)
        b->omega += inverseInertiaWorldRaw(b, cross(r, j));
    b->freezeCounter = 0;
}

void* NewtonJointGetUserData(const NewtonJoint* joint) {
    auto* j = jointOf(joint);
    return j ? j->userData : nullptr;
}

void NewtonJointSetUserData(const NewtonJoint* joint, void* userData) {
    if (auto* j = jointOf(joint))
        j->userData = userData;
}

int NewtonJointGetCollisionState(const NewtonJoint* joint) {
    auto* j = jointOf(joint);
    return j ? j->collisionState : 0;
}

void NewtonJointSetCollisionState(const NewtonJoint* joint, int state) {
    if (auto* j = jointOf(joint))
        j->collisionState = state != 0;
}

dFloat NewtonJointGetStiffness(const NewtonJoint* joint) {
    auto* j = jointOf(joint);
    return j ? j->stiffness : 0;
}

void NewtonJointSetStiffness(const NewtonJoint* joint, dFloat state) {
    if (auto* j = jointOf(joint))
        j->stiffness = std::max<dFloat>(0, std::min<dFloat>(1, state));
}

void NewtonJointSetDestructor(const NewtonJoint* joint, NewtonConstraintDestructor destructor) {
    if (auto* j = jointOf(joint))
        j->destructor = destructor;
}

static void unregisterJointAttachments(const JointImpl* j) {
    if (!j)
        return;
    if (j->child && j->child->jointAttachmentCount)
        --j->child->jointAttachmentCount;
    if (j->parent && j->parent != j->child && j->parent->jointAttachmentCount)
        --j->parent->jointAttachmentCount;
}

void NewtonDestroyJoint(const NewtonWorld* world, const NewtonJoint* joint) {
    auto* w = worldOf(world);
    auto* j = jointOf(joint);
    if (!w || !j || j->world != w)
        return;
    if (j->destructor)
        j->destructor(jointHandle(j));
    auto it = std::find(w->joints.begin(), w->joints.end(), j);
    if (it != w->joints.end())
        w->joints.erase(it);
    unregisterJointAttachments(j);
    delete j;
}

static JointImpl* createJoint(const NewtonWorld* world, JointType type, const dFloat* pivot,
                              const dFloat* pin, const NewtonBody* child,
                              const NewtonBody* parent) {
    auto* w = worldOf(world);
    auto* a = bodyOf(child);
    auto* b = bodyOf(parent);
    if (!w || !a || a->world != w)
        return nullptr;
    auto* j = new (std::nothrow) JointImpl();
    if (!j)
        return nullptr;
    j->world = w;
    j->type = type;
    j->child = a;
    j->parent = b;
    j->pivot = load3(pivot);
    j->pin = normalized(load3(pin));
    j->baseWorldAxis = j->pin;
    Vec3 tangent = std::abs(j->pin.y) < static_cast<dFloat>(0.9)
                       ? normalized(cross(j->pin, Vec3{0, 1, 0}))
                       : normalized(cross(j->pin, Vec3{1, 0, 0}));
    j->baseWorldTangent = tangent;
    j->pin1 = normalized(cross(j->pin, tangent));
    j->childLocalPivot = inverseTransformPoint(a->matrix, j->pivot);
    j->parentLocalPivot = b ? inverseTransformPoint(b->matrix, j->pivot) : j->pivot;
    j->childLocalAxis = inverseTransformDirection(a->matrix, j->pin);
    j->parentLocalAxis = b ? inverseTransformDirection(b->matrix, j->pin) : j->pin;
    j->childLocalTangent = inverseTransformDirection(a->matrix, tangent);
    j->parentLocalTangent = b ? inverseTransformDirection(b->matrix, tangent) : tangent;
    j->childReference = rotationOnly(a->matrix);
    j->parentReference = b ? rotationOnly(b->matrix) : Matrix{};
    w->joints.push_back(j);
    ++a->jointAttachmentCount;
    if (b && b != a)
        ++b->jointAttachmentCount;
    return j;
}

NewtonJoint* NewtonConstraintCreateBall(const NewtonWorld* w, const dFloat* pivot,
                                        const NewtonBody* child, const NewtonBody* parent) {
    auto* j = createJoint(w, JointType::Ball, pivot, nullptr, child, parent);
    return jointHandle(j);
}

void NewtonBallSetUserCallback(const NewtonJoint* joint, NewtonBallCallBack callback) {
    if (auto* j = jointOf(joint))
        j->ballCallback = callback;
}

void NewtonBallGetJointAngle(const NewtonJoint* joint, dFloat* angle) {
    auto* j = jointOf(joint);
    if (!angle)
        return;
    const Vec3 e =
        j ? relativeEuler(j->child, j->parent, j->childReference, j->parentReference) : Vec3{};
    angle[0] = e.x;
    angle[1] = e.y;
    angle[2] = e.z;
}

void NewtonBallGetJointOmega(const NewtonJoint* joint, dFloat* omega) {
    auto* j = jointOf(joint);
    if (omega)
        store3(omega,
               j && j->child ? j->child->omega - (j->parent ? j->parent->omega : Vec3{}) : Vec3{});
}

void NewtonBallGetJointForce(const NewtonJoint* joint, dFloat* force) {
    auto* j = jointOf(joint);
    if (force)
        store3(force, j ? j->force : Vec3{});
}

void NewtonBallSetConeLimits(const NewtonJoint* joint, const dFloat* pin, dFloat maxCone,
                             dFloat maxTwist) {
    if (auto* j = jointOf(joint)) {
        const Vec3 axis = normalized(load3(pin), j->baseWorldAxis);
        j->pin = axis;
        j->baseWorldAxis = axis;
        j->childLocalAxis = j->child ? inverseTransformDirection(j->child->matrix, axis) : axis;
        j->parentLocalAxis = j->parent ? inverseTransformDirection(j->parent->matrix, axis) : axis;
        const Vec3 seed =
            std::abs(axis.y) < static_cast<dFloat>(0.85) ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
        const Vec3 tangent = normalized(cross(seed, axis), Vec3{1, 0, 0});
        j->baseWorldTangent = tangent;
        j->childLocalTangent =
            j->child ? inverseTransformDirection(j->child->matrix, tangent) : tangent;
        j->parentLocalTangent =
            j->parent ? inverseTransformDirection(j->parent->matrix, tangent) : tangent;
        j->maxConeAngle = std::max<dFloat>(0, maxCone);
        j->maxTwistAngle = std::max<dFloat>(0, maxTwist);
    }
}

NewtonJoint* NewtonConstraintCreateHinge(const NewtonWorld* w, const dFloat* pivot,
                                         const dFloat* pin, const NewtonBody* child,
                                         const NewtonBody* parent) {
    return jointHandle(createJoint(w, JointType::Hinge, pivot, pin, child, parent));
}

void NewtonHingeSetUserCallback(const NewtonJoint* joint, NewtonHingeCallBack callback) {
    if (auto* j = jointOf(joint))
        j->hingeCallback = callback;
}

dFloat NewtonHingeGetJointAngle(const NewtonJoint* joint) {
    auto* j = jointOf(joint);
    if (!j)
        return 0;
    updateJointCoordinates(j);
    return j->angle;
}

dFloat NewtonHingeGetJointOmega(const NewtonJoint* joint) {
    auto* j = jointOf(joint);
    if (!j)
        return 0;
    updateJointCoordinates(j);
    return j->angularSpeed;
}

void NewtonHingeGetJointForce(const NewtonJoint* joint, dFloat* force) {
    auto* j = jointOf(joint);
    if (force)
        store3(force, j ? j->force : Vec3{});
}

dFloat NewtonHingeCalculateStopAlpha(const NewtonJoint* joint,
                                     const NewtonHingeSliderUpdateDesc* desc, dFloat targetAngle) {
    auto* j = jointOf(joint);
    if (!j || !desc || desc->m_timestep <= kEpsilon)
        return 0;
    // Compute Newton 1.53's stop-restoring angular acceleration: asymmetric
    // stiffness (100 below target, 1600 above) with one-sided velocity braking.
    const dFloat angle = NewtonHingeGetJointAngle(joint);
    const dFloat error = targetAngle - angle;
    if (error == static_cast<dFloat>(0))
        return 0;
    dFloat speed = NewtonHingeGetJointOmega(joint);
    if (error < 0) {
        if (speed < 0)
            speed = 0;
        return error * static_cast<dFloat>(100) -
               (speed * static_cast<dFloat>(1.01)) / desc->m_timestep;
    }
    if (speed > 0)
        speed = 0;
    return error * static_cast<dFloat>(1600) -
           (speed * static_cast<dFloat>(1.01)) / desc->m_timestep;
}

NewtonJoint* NewtonConstraintCreateSlider(const NewtonWorld* w, const dFloat* pivot,
                                          const dFloat* pin, const NewtonBody* child,
                                          const NewtonBody* parent) {
    return jointHandle(createJoint(w, JointType::Slider, pivot, pin, child, parent));
}

void NewtonSliderSetUserCallback(const NewtonJoint* joint, NewtonSliderCallBack callback) {
    if (auto* j = jointOf(joint))
        j->sliderCallback = callback;
}

dFloat NewtonSliderGetJointPosit(const NewtonJoint* joint) {
    auto* j = jointOf(joint);
    if (!j)
        return 0;
    updateJointCoordinates(j);
    return j->position;
}

dFloat NewtonSliderGetJointVeloc(const NewtonJoint* joint) {
    auto* j = jointOf(joint);
    if (!j)
        return 0;
    updateJointCoordinates(j);
    return j->linearSpeed;
}

void NewtonSliderGetJointForce(const NewtonJoint* joint, dFloat* force) {
    auto* j = jointOf(joint);
    if (force)
        store3(force, j ? j->force : Vec3{});
}

dFloat NewtonSliderCalculateStopAccel(const NewtonJoint* joint,
                                      const NewtonHingeSliderUpdateDesc* desc,
                                      dFloat targetPosition) {
    auto* j = jointOf(joint);
    if (!j || !desc || desc->m_timestep <= kEpsilon)
        return 0;
    // Compute Newton 1.53's slider stop acceleration: proportional pull toward
    // the limit with one-sided braking only when moving further past the stop.
    const dFloat position = NewtonSliderGetJointPosit(joint);
    dFloat speed = NewtonSliderGetJointVeloc(joint);
    if (targetPosition < position) {
        if (speed < 0)
            speed = 0;
    } else if (position < targetPosition) {
        if (speed > 0)
            speed = 0;
    } else {
        return 0;
    }
    return (targetPosition - position) * static_cast<dFloat>(100) -
           (speed * static_cast<dFloat>(1.01)) / desc->m_timestep;
}

NewtonJoint* NewtonConstraintCreateCorkscrew(const NewtonWorld* w, const dFloat* pivot,
                                             const dFloat* pin, const NewtonBody* child,
                                             const NewtonBody* parent) {
    return jointHandle(createJoint(w, JointType::Corkscrew, pivot, pin, child, parent));
}

void NewtonCorkscrewSetUserCallback(const NewtonJoint* joint, NewtonCorkscrewCallBack callback) {
    if (auto* j = jointOf(joint))
        j->corkscrewCallback = callback;
}

dFloat NewtonCorkscrewGetJointPosit(const NewtonJoint* joint) {
    return NewtonSliderGetJointPosit(joint);
}

dFloat NewtonCorkscrewGetJointAngle(const NewtonJoint* joint) {
    return NewtonHingeGetJointAngle(joint);
}

dFloat NewtonCorkscrewGetJointVeloc(const NewtonJoint* joint) {
    return NewtonSliderGetJointVeloc(joint);
}

dFloat NewtonCorkscrewGetJointOmega(const NewtonJoint* joint) {
    return NewtonHingeGetJointOmega(joint);
}

void NewtonCorkscrewGetJointForce(const NewtonJoint* joint, dFloat* force) {
    NewtonSliderGetJointForce(joint, force);
}

dFloat NewtonCorkscrewCalculateStopAlpha(const NewtonJoint* joint,
                                         const NewtonHingeSliderUpdateDesc* desc, dFloat angle) {
    return NewtonHingeCalculateStopAlpha(joint, desc, angle);
}

dFloat NewtonCorkscrewCalculateStopAccel(const NewtonJoint* joint,
                                         const NewtonHingeSliderUpdateDesc* desc, dFloat position) {
    return NewtonSliderCalculateStopAccel(joint, desc, position);
}

}  // extern "C"

/*
 * Stub implementations for unused Newton 1.53 entry points.
 * Provided for ABI/link completeness; Penumbra does not call these functions.
 */
extern "C" {
void NewtonMaterialGetContactTangentDirections(const NewtonMaterial* material, dFloat* dir0,
                                               dFloat* dir) {
    auto* m = materialOf(material);
    auto* c = m ? m->contact : nullptr;
    if (dir0)
        store3(dir0, c ? c->tangentDirection[0] : Vec3{1, 0, 0});
    if (dir)
        store3(dir, c ? c->tangentDirection[1] : Vec3{0, 0, 1});
}

void NewtonMaterialSetContactSoftness(const NewtonMaterial* material, dFloat softness) {
    auto* m = materialOf(material);
    if (m && m->contact)
        m->contact->softness =
            softness < static_cast<dFloat>(0.01)
                ? static_cast<dFloat>(0.01)
                : (softness > static_cast<dFloat>(0.7) ? static_cast<dFloat>(0.7) : softness);
}

void NewtonMaterialSetContactElasticity(const NewtonMaterial* material, dFloat restitution) {
    auto* m = materialOf(material);
    if (m && m->contact)
        m->contact->elasticity =
            restitution < static_cast<dFloat>(0.01)
                ? static_cast<dFloat>(0.01)
                : (restitution > static_cast<dFloat>(2) ? static_cast<dFloat>(2) : restitution);
}

void NewtonMaterialSetContactFrictionState(const NewtonMaterial* material, int state, int index) {
    auto* m = materialOf(material);
    if (m && m->contact && index >= 0 && index < 2)
        m->contact->frictionEnabled[index] = state != 0;
}

void NewtonMaterialSetContactStaticFrictionCoef(const NewtonMaterial* material, dFloat coef,
                                                int index) {
    auto* m = materialOf(material);
    if (m && m->contact && index >= 0 && index < 2) {
        auto* c = m->contact;
        if (coef < c->kineticFriction[index])
            c->staticFriction[index] = c->kineticFriction[index];
        else
            c->staticFriction[index] =
                coef <= static_cast<dFloat>(2) ? coef : static_cast<dFloat>(2);
    }
}

void NewtonMaterialSetContactKineticFrictionCoef(const NewtonMaterial* material, dFloat coef,
                                                 int index) {
    auto* m = materialOf(material);
    if (m && m->contact && index >= 0 && index < 2) {
        auto* c = m->contact;
        c->kineticFriction[index] =
            materialClamp(coef, static_cast<dFloat>(0.01), c->staticFriction[index]);
    }
}

void NewtonMaterialSetContactNormalAcceleration(const NewtonMaterial* material, dFloat accel) {
    auto* m = materialOf(material);
    if (m && m->contact)
        m->contact->normalAcceleration = accel;
}

void NewtonMaterialSetContactNormalDirection(const NewtonMaterial* material,
                                             const dFloat* directionVector) {
    auto* m = materialOf(material);
    if (m && m->contact && directionVector)
        m->contact->normal = normalized(load3(directionVector));
}

void NewtonMaterialSetContactTangentAcceleration(const NewtonMaterial* material, dFloat accel,
                                                 int index) {
    auto* m = materialOf(material);
    if (m && m->contact && index >= 0 && index < 2)
        m->contact->tangentAcceleration[index] = accel;
}

void NewtonMaterialContactRotateTangentDirections(const NewtonMaterial* material,
                                                  const dFloat* directionVector) {
    auto* m = materialOf(material);
    if (!m || !m->contact || !directionVector)
        return;
    auto* c = m->contact;
    Vec3 n = normalized(c->normal);
    Vec3 d = load3(directionVector);
    d = normalized(d - n * dot(d, n), c->tangentDirection[0]);
    c->tangentDirection[0] = d;
    c->tangentDirection[1] = normalized(cross(n, d), Vec3{0, 0, 1});
}

NewtonCollision* NewtonCreateCone(
    const NewtonWorld* newtonWorld, dFloat radius, dFloat height,
    const dFloat* offsetMatrix) { // Approximated by its enclosing cylinder.
    return NewtonCreateCylinder(newtonWorld, radius, height, offsetMatrix);
}

NewtonCollision* NewtonCreateChamferCylinder(
    const NewtonWorld* newtonWorld, dFloat radius, dFloat height,
    const dFloat* offsetMatrix) { // Approximated by a cylinder.
    return NewtonCreateCylinder(newtonWorld, radius, height, offsetMatrix);
}

NewtonCollision* NewtonCreateConvexHull(const NewtonWorld* newtonWorld, int count,
                                        const dFloat* vertexCloud, int strideInBytes,
                                        const dFloat* offsetMatrix) {
    if (!vertexCloud || count <= 0)
        return nullptr;
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(vertexCloud);
    const int stride = strideInBytes > 0 ? strideInBytes : static_cast<int>(3 * sizeof(dFloat));
    Vec3 lo{std::numeric_limits<dFloat>::max(), std::numeric_limits<dFloat>::max(),
            std::numeric_limits<dFloat>::max()},
        hi{-lo.x, -lo.y, -lo.z};
    for (int i = 0; i < count; i++) {
        const dFloat* v =
            reinterpret_cast<const dFloat*>(bytes + static_cast<std::size_t>(i) * stride);
        lo.x = std::min(lo.x, v[0]);
        lo.y = std::min(lo.y, v[1]);
        lo.z = std::min(lo.z, v[2]);
        hi.x = std::max(hi.x, v[0]);
        hi.y = std::max(hi.y, v[1]);
        hi.z = std::max(hi.z, v[2]);
    }
    Matrix m(offsetMatrix);
    const Vec3 center = (lo + hi) * 0.5f;
    m.m[12] += center.x;
    m.m[13] += center.y;
    m.m[14] += center.z;
    auto* c = newCollision(worldOf(newtonWorld), ShapeType::Box, m.m.data());
    if (c)
        c->size = hi - lo;
    return collisionHandle(c);
}

NewtonCollision* NewtonCreateConvexHullModifier(const NewtonWorld* newtonWorld,
                                                const NewtonCollision* convexHullCollision) {
    auto* src = collisionOf(convexHullCollision);
    if (!src || src->world != worldOf(newtonWorld))
        return nullptr;
    auto* c = newCollision(src->world, src->type, src->offset.m.data());
    if (!c)
        return nullptr;
    c->size = src->size;
    c->triangles = src->triangles;
    c->userId = src->userId;
    c->treeCallback = src->treeCallback;
    for (auto* child : src->children) {
        retainCollision(child);
        c->children.push_back(child);
    }
    return collisionHandle(c);
}

void NewtonConvexHullModifierGetMatrix(const NewtonCollision* convexHullCollision, dFloat* matrix) {
    auto* c = collisionOf(convexHullCollision);
    if (c && matrix)
        std::copy(c->offset.m.begin(), c->offset.m.end(), matrix);
}

void NewtonConvexHullModifierSetMatrix(const NewtonCollision* convexHullCollision,
                                       const dFloat* matrix) {
    auto* c = collisionOf(convexHullCollision);
    if (c && matrix)
        c->offset = Matrix(matrix);
}

void NewtonConvexCollisionSetUserID(const NewtonCollision* convexCollision, unsigned id) {
    if (auto* c = collisionOf(convexCollision))
        c->userId = id;
}

unsigned NewtonConvexCollisionGetUserID(const NewtonCollision* convexCollision) {
    auto* c = collisionOf(convexCollision);
    return c ? c->userId : 0;
}

dFloat NewtonConvexCollisionCalculateVolume(const NewtonCollision* convexCollision) {
    auto* c = collisionOf(convexCollision);
    if (!c)
        return 0;
    const dFloat x = std::abs(c->size.x), y = std::abs(c->size.y), z = std::abs(c->size.z);
    switch (c->type) {
    case ShapeType::Sphere:
        return static_cast<dFloat>(4.0 / 3.0) * kPi * x * y * z;
    case ShapeType::Box:
        return x * y * z;
    case ShapeType::Cylinder:
        return kPi * x * x * y;
    case ShapeType::Capsule:
        return kPi * x * x * std::max<dFloat>(0, y - 2 * x) +
               static_cast<dFloat>(4.0 / 3.0) * kPi * x * x * x;
    case ShapeType::Compound: {
        dFloat total = 0;
        for (auto* child : c->children)
            total += NewtonConvexCollisionCalculateVolume(collisionHandle(child));
        return total;
    }
    default:
        return 0;
    }
}

void NewtonCollisionMakeUnique(const NewtonWorld* newtonWorld, const NewtonCollision* collision) {
    (void)newtonWorld;
    (void)collision;
}

NewtonCollision*
NewtonCreateUserMeshCollision(const NewtonWorld* newtonWorld, const dFloat* minBox,
                              const dFloat* maxBox, void* userData,
                              NewtonUserMeshCollisionCollideCallback collideCallback,
                              NewtonUserMeshCollisionRayHitCallback rayHitCallback,
                              NewtonUserMeshCollisionDestroyCallback destroyCallback) {
    (void)newtonWorld;
    (void)minBox;
    (void)maxBox;
    (void)userData;
    (void)collideCallback;
    (void)rayHitCallback;
    (void)destroyCallback;
    return nullptr;
}

void NewtonTreeCollisionSerialize(const NewtonCollision* treeCollision,
                                  NewtonSerialize serializeFunction, void* serializeHandle) {
    (void)treeCollision;
    (void)serializeFunction;
    (void)serializeHandle;
}

NewtonCollision* NewtonCreateTreeCollisionFromSerialization(
    const NewtonWorld* newtonWorld, NewtonTreeCollisionCallback userCallback,
    NewtonDeserialize deserializeFunction, void* serializeHandle) {
    (void)newtonWorld;
    (void)userCallback;
    (void)deserializeFunction;
    (void)serializeHandle;
    return nullptr;
}

int NewtonTreeCollisionGetFaceAtribute(const NewtonCollision* treeCollision,
                                       const int* faceIndexArray) {
    auto* c = collisionOf(treeCollision);
    if (!c || c->type != ShapeType::Tree || !faceIndexArray || faceIndexArray[0] < 0 ||
        static_cast<std::size_t>(faceIndexArray[0]) >= c->triangles.size())
        return 0;
    return c->triangles[static_cast<std::size_t>(faceIndexArray[0])].attribute;
}

void NewtonTreeCollisionSetFaceAtribute(const NewtonCollision* treeCollision,
                                        const int* faceIndexArray, int attribute) {
    auto* c = collisionOf(treeCollision);
    if (c && c->type == ShapeType::Tree && faceIndexArray && faceIndexArray[0] >= 0 &&
        static_cast<std::size_t>(faceIndexArray[0]) < c->triangles.size())
        c->triangles[static_cast<std::size_t>(faceIndexArray[0])].attribute = attribute;
}

int NewtonCollisionPointDistance(const NewtonWorld* newtonWorld, const dFloat* point,
                                 const NewtonCollision* collsion, const dFloat* matrix,
                                 dFloat* contact, dFloat* normal) {
    (void)newtonWorld;
    auto* c = collisionOf(collsion);
    if (!c || !point || !matrix)
        return 0;
    const Matrix m = multiply(Matrix(matrix), c->offset);
    const Vec3 p = inverseTransformPoint(m, load3(point));
    Vec3 q{}, n{};
    if (c->type == ShapeType::Sphere) {
        const dFloat r = std::max({std::abs(c->size.x), std::abs(c->size.y), std::abs(c->size.z)});
        n = normalized(p);
        q = n * r;
    } else {
        const Vec3 e = halfExtents(c);
        q = clampVec(p, e * -1.0f, e);
        n = normalized(p - q, normalized(p));
    }
    if (contact)
        store3(contact, transformPoint(m, q));
    if (normal)
        store3(normal, normalized(transformDirection(m, n)));
    return length2(p - q) <= kEpsilon * kEpsilon ? 1 : 0;
}

int NewtonCollisionClosestPoint(const NewtonWorld* newtonWorld, const NewtonCollision* collsionA,
                                const dFloat* matrixA, const NewtonCollision* collsionB,
                                const dFloat* matrixB, dFloat* contactA, dFloat* contactB,
                                dFloat* normalAB) {
    (void)newtonWorld;
    auto* a = collisionOf(collsionA);
    auto* b = collisionOf(collsionB);
    if (!a || !b || !matrixA || !matrixB)
        return 0;
    const Matrix ma = multiply(Matrix(matrixA), a->offset);
    const Matrix mb = multiply(Matrix(matrixB), b->offset);
    CollisionResult r;
    if (!collideShapes(a, ma, b, mb, r))
        return 0;
    if (contactA)
        store3(contactA, r.point - r.normal * (r.penetration * 0.5f));
    if (contactB)
        store3(contactB, r.point + r.normal * (r.penetration * 0.5f));
    if (normalAB)
        store3(normalAB, r.normal);
    return 1;
}

int NewtonCollisionCollideContinue(const NewtonWorld* newtonWorld, int maxSize,
                                   const dFloat timestap, const NewtonCollision* collsionA,
                                   const dFloat* matrixA, const dFloat* velocA,
                                   const dFloat* omegaA, const NewtonCollision* collsionB,
                                   const dFloat* matrixB, const dFloat* velocB,
                                   const dFloat* omegaB, dFloat* timeOfImpact, dFloat* contacts,
                                   dFloat* normals, dFloat* penetration) {
    (void)velocA;
    (void)omegaA;
    (void)velocB;
    (void)omegaB;
    const int hit = NewtonCollisionCollide(newtonWorld, maxSize, collsionA, matrixA, collsionB,
                                           matrixB, contacts, normals, penetration);
    if (timeOfImpact)
        *timeOfImpact = hit ? 0 : std::max<dFloat>(0, timestap);
    return hit;
}

dFloat NewtonCollisionRayCast(const NewtonCollision* collision, const dFloat* p0, const dFloat* p1,
                              dFloat* normals, int* attribute) {
    auto* c = collisionOf(collision);
    if (!c || !p0 || !p1)
        return 1;
    std::vector<RayHit> hits;
    rayCollision(c, c->offset, load3(p0), load3(p1), hits, nullptr);
    if (hits.empty())
        return 1;
    const auto it = std::min_element(hits.begin(), hits.end(),
                                     [](const RayHit& a, const RayHit& b) { return a.t < b.t; });
    if (normals)
        store3(normals, it->normal);
    if (attribute)
        *attribute = it->attribute;
    return it->t;
}

void NewtonCollisionCalculateAABB(const NewtonCollision* collision, const dFloat* matrix,
                                  dFloat* p0, dFloat* p1) {
    auto* c = collisionOf(collision);
    if (!c || !matrix)
        return;
    const dFloat inf = std::numeric_limits<dFloat>::max();
    Vec3 lo{inf, inf, inf}, hi{-inf, -inf, -inf};
    const Matrix m = multiply(Matrix(matrix), c->offset);
    if (!collisionAabb(c, m, lo, hi)) {
        const Vec3 center = shapeCenter(c, m);
        lo = hi = center;
    }
    if (p0)
        store3(p0, lo);
    if (p1)
        store3(p1, hi);
}

void NewtonGetEulerAngle(const dFloat* matrix, dFloat* eulersAngles) {
    if (!matrix || !eulersAngles)
        return;
    const dFloat sy = std::max<dFloat>(-1, std::min<dFloat>(1, -matrix[2]));
    const dFloat y = std::asin(sy);
    dFloat x = 0, z = 0;
    if (std::abs(std::cos(y)) > kEpsilon) {
        x = std::atan2(matrix[6], matrix[10]);
        z = std::atan2(matrix[1], matrix[0]);
    } else {
        x = std::atan2(-matrix[9], matrix[5]);
    }
    eulersAngles[0] = x;
    eulersAngles[1] = y;
    eulersAngles[2] = z;
}

void NewtonSetEulerAngle(const dFloat* eulersAngles, dFloat* matrix) {
    if (!eulersAngles || !matrix)
        return;
    const dFloat x = eulersAngles[0], y = eulersAngles[1], z = eulersAngles[2];
    const dFloat cx = std::cos(x), sx = std::sin(x), cy = std::cos(y), sy = std::sin(y),
                 cz = std::cos(z), sz = std::sin(z);
    Matrix m;
    m.m[0] = cy * cz;
    m.m[1] = cy * sz;
    m.m[2] = -sy;
    m.m[4] = sx * sy * cz - cx * sz;
    m.m[5] = sx * sy * sz + cx * cz;
    m.m[6] = sx * cy;
    m.m[8] = cx * sy * cz + sx * sz;
    m.m[9] = cx * sy * sz - sx * cz;
    m.m[10] = cx * cy;
    std::copy(m.m.begin(), m.m.end(), matrix);
}

void NewtonBodySetMatrixRecursive(const NewtonBody* body, const dFloat* matrix) {
    NewtonBodySetMatrix(body, matrix);
}

NewtonJoint* NewtonConstraintCreateUniversal(const NewtonWorld* newtonWorld,
                                             const dFloat* pivotPoint, const dFloat* pinDir0,
                                             const dFloat* pinDir1, const NewtonBody* childBody,
                                             const NewtonBody* parentBody) {
    auto* j =
        createJoint(newtonWorld, JointType::Universal, pivotPoint, pinDir0, childBody, parentBody);
    if (j && pinDir1)
        j->pin1 = normalized(load3(pinDir1));
    return jointHandle(j);
}

void NewtonUniversalSetUserCallback(const NewtonJoint* universal,
                                    NewtonUniversalCallBack callback) {
    if (auto* j = jointOf(universal))
        j->universalCallback = callback;
}

dFloat NewtonUniversalGetJointAngle0(const NewtonJoint* universal) {
    auto* j = jointOf(universal);
    return j ? j->angle : 0;
}

dFloat NewtonUniversalGetJointAngle1(const NewtonJoint* universal) {
    auto* j = jointOf(universal);
    return j ? j->position : 0;
}

dFloat NewtonUniversalGetJointOmega0(const NewtonJoint* universal) {
    auto* j = jointOf(universal);
    return j && j->child
               ? dot(j->child->omega - (j->parent ? j->parent->omega : Vec3{}), normalized(j->pin))
               : 0;
}

dFloat NewtonUniversalGetJointOmega1(const NewtonJoint* universal) {
    auto* j = jointOf(universal);
    return j && j->child
               ? dot(j->child->omega - (j->parent ? j->parent->omega : Vec3{}), normalized(j->pin1))
               : 0;
}

void NewtonUniversalGetJointForce(const NewtonJoint* universal, dFloat* force) {
    auto* j = jointOf(universal);
    if (force)
        store3(force, j ? j->force : Vec3{});
}

dFloat NewtonUniversalCalculateStopAlpha0(const NewtonJoint* universal,
                                          const NewtonHingeSliderUpdateDesc* desc, dFloat angle) {
    return NewtonHingeCalculateStopAlpha(universal, desc, angle);
}

dFloat NewtonUniversalCalculateStopAlpha1(const NewtonJoint* universal,
                                          const NewtonHingeSliderUpdateDesc* desc, dFloat angle) {
    return NewtonHingeCalculateStopAlpha(universal, desc, angle);
}

NewtonJoint* NewtonConstraintCreateUpVector(const NewtonWorld* newtonWorld, const dFloat* pinDir,
                                            const NewtonBody* body) {
    auto* b = bodyOf(body);
    if (!b || b->world != worldOf(newtonWorld))
        return nullptr;
    auto* j = new (std::nothrow) JointImpl();
    if (!j)
        return nullptr;
    j->world = b->world;
    j->type = JointType::UpVector;
    j->child = b;
    j->pivot = bodyPosition(b);
    j->pin = normalized(load3(pinDir));
    j->childLocalPivot = inverseTransformPoint(b->matrix, j->pivot);
    b->world->joints.push_back(j);
    return jointHandle(j);
}

void NewtonUpVectorGetPin(const NewtonJoint* upVector, dFloat* pin) {
    auto* j = jointOf(upVector);
    if (pin)
        store3(pin, j ? j->pin : Vec3{0, 1, 0});
}

void NewtonUpVectorSetPin(const NewtonJoint* upVector, const dFloat* pin) {
    auto* j = jointOf(upVector);
    if (j && pin)
        j->pin = normalized(load3(pin));
}

NewtonJoint* NewtonConstraintCreateUserJoint(const NewtonWorld* newtonWorld, int maxDOF,
                                             NewtonUserBilateralCallBack callback,
                                             const NewtonBody* childBody,
                                             const NewtonBody* parentBody) {
    (void)newtonWorld;
    (void)maxDOF;
    (void)callback;
    (void)childBody;
    (void)parentBody;
    return nullptr;
}

void NewtonUserJointAddLinearRow(const NewtonJoint* joint, const dFloat* pivot0,
                                 const dFloat* pivot1, const dFloat* dir) {
    (void)joint;
    (void)pivot0;
    (void)pivot1;
    (void)dir;
}

void NewtonUserJointAddAngularRow(const NewtonJoint* joint, dFloat relativeAngle,
                                  const dFloat* dir) {
    (void)joint;
    (void)relativeAngle;
    (void)dir;
}

void NewtonUserJointAddGeneralRow(const NewtonJoint* joint, const dFloat* jacobian0,
                                  const dFloat* jacobian1) {
    (void)joint;
    (void)jacobian0;
    (void)jacobian1;
}

void NewtonUserJointSetRowMinimumFriction(const NewtonJoint* joint, dFloat friction) {
    (void)joint;
    (void)friction;
}

void NewtonUserJointSetRowMaximumFriction(const NewtonJoint* joint, dFloat friction) {
    (void)joint;
    (void)friction;
}

void NewtonUserJointSetRowAcceleration(const NewtonJoint* joint, dFloat acceleration) {
    (void)joint;
    (void)acceleration;
}

void NewtonUserJointSetRowSpringDamperAcceleration(const NewtonJoint* joint, dFloat springK,
                                                   dFloat springD) {
    (void)joint;
    (void)springK;
    (void)springD;
}

void NewtonUserJointSetRowStiffness(const NewtonJoint* joint, dFloat stiffness) {
    (void)joint;
    (void)stiffness;
}

dFloat NewtonUserJointGetRowForce(const NewtonJoint* joint, int row) {
    (void)joint;
    (void)row;
    return {};
}

NewtonRagDoll* NewtonCreateRagDoll(const NewtonWorld* newtonWorld) {
    (void)newtonWorld;
    return nullptr;
}

void NewtonDestroyRagDoll(const NewtonWorld* newtonWorld, const NewtonRagDoll* ragDoll) {
    (void)newtonWorld;
    (void)ragDoll;
}

void NewtonRagDollBegin(const NewtonRagDoll* ragDoll) {
    (void)ragDoll;
}

void NewtonRagDollEnd(const NewtonRagDoll* ragDoll) {
    (void)ragDoll;
}

NewtonRagDollBone* NewtonRagDollFindBone(const NewtonRagDoll* ragDoll, int id) {
    (void)ragDoll;
    (void)id;
    return nullptr;
}

void NewtonRagDollSetForceAndTorqueCallback(const NewtonRagDoll* ragDoll,
                                            NewtonApplyForceAndTorque callback) {
    (void)ragDoll;
    (void)callback;
}

void NewtonRagDollSetTransformCallback(const NewtonRagDoll* ragDoll,
                                       NewtonSetRagDollTransform callback) {
    (void)ragDoll;
    (void)callback;
}

NewtonRagDollBone* NewtonRagDollAddBone(const NewtonRagDoll* ragDoll,
                                        const NewtonRagDollBone* parent, void* userData,
                                        dFloat mass, const dFloat* matrix,
                                        const NewtonCollision* boneCollision, const dFloat* size) {
    (void)ragDoll;
    (void)parent;
    (void)userData;
    (void)mass;
    (void)matrix;
    (void)boneCollision;
    (void)size;
    return nullptr;
}

void* NewtonRagDollBoneGetUserData(const NewtonRagDollBone* bone) {
    (void)bone;
    return nullptr;
}

NewtonBody* NewtonRagDollBoneGetBody(const NewtonRagDollBone* bone) {
    (void)bone;
    return nullptr;
}

void NewtonRagDollBoneSetID(const NewtonRagDollBone* bone, int id) {
    (void)bone;
    (void)id;
}

void NewtonRagDollBoneSetLimits(const NewtonRagDollBone* bone, const dFloat* coneDir,
                                dFloat minConeAngle, dFloat maxConeAngle, dFloat maxTwistAngle,
                                const dFloat* bilateralConeDir, dFloat negativeBilateralConeAngle,
                                dFloat positiveBilateralConeAngle) {
    (void)bone;
    (void)coneDir;
    (void)minConeAngle;
    (void)maxConeAngle;
    (void)maxTwistAngle;
    (void)bilateralConeDir;
    (void)negativeBilateralConeAngle;
    (void)positiveBilateralConeAngle;
}

void NewtonRagDollBoneGetLocalMatrix(const NewtonRagDollBone* bone, dFloat* matrix) {
    (void)bone;
    (void)matrix;
}

void NewtonRagDollBoneGetGlobalMatrix(const NewtonRagDollBone* bone, dFloat* matrix) {
    (void)bone;
    (void)matrix;
}

NewtonJoint* NewtonConstraintCreateVehicle(const NewtonWorld* newtonWorld, const dFloat* upDir,
                                           const NewtonBody* body) {
    (void)newtonWorld;
    (void)upDir;
    (void)body;
    return nullptr;
}

void NewtonVehicleReset(const NewtonJoint* vehicle) {
    (void)vehicle;
}

void NewtonVehicleSetTireCallback(const NewtonJoint* vehicle, NewtonVehicleTireUpdate update) {
    (void)vehicle;
    (void)update;
}

void* NewtonVehicleAddTire(const NewtonJoint* vehicle, const dFloat* localMatrix, const dFloat* pin,
                           dFloat mass, dFloat width, dFloat radius, dFloat suspesionShock,
                           dFloat suspesionSpring, dFloat suspesionLength, void* userData,
                           int collisionID) {
    (void)vehicle;
    (void)localMatrix;
    (void)pin;
    (void)mass;
    (void)width;
    (void)radius;
    (void)suspesionShock;
    (void)suspesionSpring;
    (void)suspesionLength;
    (void)userData;
    (void)collisionID;
    return nullptr;
}

void NewtonVehicleRemoveTire(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
}

void* NewtonVehicleGetFirstTireID(const NewtonJoint* vehicle) {
    (void)vehicle;
    return nullptr;
}

void* NewtonVehicleGetNextTireID(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return nullptr;
}

int NewtonVehicleTireIsAirBorne(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return {};
}

int NewtonVehicleTireLostSideGrip(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return {};
}

int NewtonVehicleTireLostTraction(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return {};
}

void* NewtonVehicleGetTireUserData(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return nullptr;
}

dFloat NewtonVehicleGetTireOmega(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return {};
}

dFloat NewtonVehicleGetTireNormalLoad(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return {};
}

dFloat NewtonVehicleGetTireSteerAngle(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return {};
}

dFloat NewtonVehicleGetTireLateralSpeed(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return {};
}

dFloat NewtonVehicleGetTireLongitudinalSpeed(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return {};
}

void NewtonVehicleGetTireMatrix(const NewtonJoint* vehicle, void* tireId, dFloat* matrix) {
    (void)vehicle;
    (void)tireId;
    (void)matrix;
}

void NewtonVehicleSetTireTorque(const NewtonJoint* vehicle, void* tireId, dFloat torque) {
    (void)vehicle;
    (void)tireId;
    (void)torque;
}

void NewtonVehicleSetTireSteerAngle(const NewtonJoint* vehicle, void* tireId, dFloat angle) {
    (void)vehicle;
    (void)tireId;
    (void)angle;
}

void NewtonVehicleSetTireMaxSideSleepSpeed(const NewtonJoint* vehicle, void* tireId, dFloat speed) {
    (void)vehicle;
    (void)tireId;
    (void)speed;
}

void NewtonVehicleSetTireSideSleepCoeficient(const NewtonJoint* vehicle, void* tireId,
                                             dFloat coeficient) {
    (void)vehicle;
    (void)tireId;
    (void)coeficient;
}

void NewtonVehicleSetTireMaxLongitudinalSlideSpeed(const NewtonJoint* vehicle, void* tireId,
                                                   dFloat speed) {
    (void)vehicle;
    (void)tireId;
    (void)speed;
}

void NewtonVehicleSetTireLongitudinalSlideCoeficient(const NewtonJoint* vehicle, void* tireId,
                                                     dFloat coeficient) {
    (void)vehicle;
    (void)tireId;
    (void)coeficient;
}

dFloat NewtonVehicleTireCalculateMaxBrakeAcceleration(const NewtonJoint* vehicle, void* tireId) {
    (void)vehicle;
    (void)tireId;
    return {};
}

void NewtonVehicleTireSetBrakeAcceleration(const NewtonJoint* vehicle, void* tireId,
                                           dFloat accelaration, dFloat torqueLimit) {
    (void)vehicle;
    (void)tireId;
    (void)accelaration;
    (void)torqueLimit;
}
}
