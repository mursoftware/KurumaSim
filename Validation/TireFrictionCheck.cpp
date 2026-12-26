#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

// Flat, upright, prescribed-speed reference for the brush law in TireRB.cpp.
// One row represents five identical rows. Forces are averaged after settling.
namespace
{
constexpr double Pi = 3.14159265358979323846;
constexpr int Samples = 100, Rows = 5;
constexpr double LateralGrip = 1.5, NormalCap = 1000.0, Dt = 1.0 / 3000.0;

struct Tire { double radius{}, lateral{}, normal{}, longitudinal{}, muStatic{}, muSlide{}, inertia{}; };
struct Anchor { bool hit{}; double x{}, z{}; };
struct Result { double normal{}, longitudinal{}, lateral{}, ellipse{}, slidingNormal{}; };

bool ReadTire(const char* path, const std::string& section, Tire& t)
{
    std::ifstream file(path);
    std::string line, current;
    while (std::getline(file, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line.front() == '[') current = line;
        if (current != section) continue;
        const auto pos = line.find('=');
        if (pos == std::string::npos) continue;
        std::string key = line.substr(0, pos);
        const auto end = key.find_last_not_of(" \t");
        if (end == std::string::npos) continue;
        key.resize(end + 1);
        std::istringstream value(line.substr(pos + 1));
        if (key == "RADIUS") value >> t.radius;
        if (key == "INERTIA") value >> t.inertia;
        if (key == "STATIC_FRICTION") value >> t.muStatic;
        if (key == "DYNAMIC_FRICTION") value >> t.muSlide;
        if (key == "SPRING_RATIO")
        {
            char a{}, b{};
            value >> t.lateral >> a >> t.normal >> b >> t.longitudinal;
            if (!value || a != ',' || b != ',') return false;
        }
    }
    return t.radius > 0 && t.lateral > 0 && t.normal > 0 && t.longitudinal > 0
        && t.muStatic > 0 && t.muSlide >= 0;
}

double HeightForLoad(const Tire& t, double load)
{
    auto normal = [&](double height)
    {
        constexpr int phases = 20000;
        double sum = 0;
        for (int i = 0; i < phases; ++i)
        {
            const double depth = t.radius * std::sin(2 * Pi * i / phases) - height;
            if (depth > 0) sum += std::min(NormalCap, t.normal * depth);
        }
        return sum * Samples / phases;
    };
    double lo = 0, hi = t.radius;
    if (normal(lo) < load) return -1;
    for (int i = 0; i < 32; ++i)
    {
        const double mid = (lo + hi) * 0.5;
        if (normal(mid) > load) lo = mid; else hi = mid;
    }
    return (lo + hi) * 0.5;
}

Result Run(const Tire& t, double height, double slip, double angleDegrees, double dt = Dt)
{
    constexpr double speed = 20.0;
    const double lateralSpeed = speed * std::tan(angleDegrees * Pi / 180);
    const double omega = speed * (1 + slip) / t.radius;
    const double patchAngle = 2 * std::acos(height / t.radius);
    const double dwell = omega > 0.01 ? patchAngle / omega : 0.0;
    const int settle = static_cast<int>(std::ceil(std::max(0.06, 4 * dwell) / dt));
    const int count = static_cast<int>(std::ceil(std::max(0.03, dwell) / dt));
    const double kx = t.lateral / Rows, kz = t.longitudinal / Rows;
    std::array<Anchor, Samples> anchors{};
    std::array<double, Samples> sinBase{}, cosBase{};
    for (int i = 0; i < Samples; ++i)
    {
        sinBase[i] = std::sin(2 * Pi * i / Samples);
        cosBase[i] = std::cos(2 * Pi * i / Samples);
    }
    Result sum{};
    for (int step = 0; step < settle + count; ++step)
    {
        const double time = step * dt, rotation = omega * time;
        const double sn = std::sin(rotation), cs = std::cos(rotation);
        const double cx = lateralSpeed * time, cz = speed * time;
        Result f{};
        for (int i = 0; i < Samples; ++i)
        {
            const double sy = sinBase[i] * cs + cosBase[i] * sn;
            const double sz = cosBase[i] * cs - sinBase[i] * sn;
            const double depth = t.radius * sy - height;
            Anchor& anchor = anchors[i];
            if (depth <= 0) { anchor.hit = false; continue; }
            if (!anchor.hit)
            {
                anchor = { true, cx, cz + t.radius * sz * height / (t.radius * sy) };
            }
            const double dx = anchor.x - cx, dz = anchor.z - (cz + t.radius * sz);
            const double normal = std::min(NormalCap / Rows, t.normal / Rows * depth);
            double fx = dx * kx, fz = dz * kz;
            const double mag = std::hypot(fx, fz);
            if (mag > t.muStatic * normal)
            {
                f.slidingNormal += normal * Rows;
                const double scale = t.muSlide * normal / mag;
                const double slideX = fx * scale, slideZ = fz * scale;
                anchor.x += (slideX - fx) / kx;
                anchor.z += (slideZ - fz) / kz;
                fx = slideX; fz = slideZ;
            }
            f.normal += normal * Rows;
            f.longitudinal += fz * Rows;
            f.lateral += fx * Rows * LateralGrip;
        }
        if (step >= settle)
        {
            sum.normal += f.normal;
            sum.longitudinal += f.longitudinal;
            sum.lateral += f.lateral;
            sum.slidingNormal += f.slidingNormal;
        }
    }
    sum.normal /= count; sum.longitudinal /= count; sum.lateral /= count;
    sum.slidingNormal /= count;
    sum.ellipse = std::hypot(sum.longitudinal, sum.lateral / LateralGrip) / sum.normal;
    return sum;
}

bool Check(const Tire& t, const char* name)
{
    bool valid = true;
    for (double load : { 1500.0, 3500.0, 6000.0 })
    {
        const double height = HeightForLoad(t, load);
        if (height <= 0) return false;
        double brake = 0, drive = 0, brakeSlip = 0, driveSlip = 0, lateral = 0, angle = 0;
        auto checkEllipse = [&](const Result& r)
        {
            if (!std::isfinite(r.ellipse) || r.ellipse > std::max(t.muStatic, t.muSlide) + 0.0001)
                valid = false;
        };
        for (int i = -100; i <= 100; ++i)
        {
            const double slip = i / 100.0;
            const Result r = Run(t, height, slip, 0);
            checkEllipse(r);
            const double mu = r.longitudinal / r.normal;
            if (slip < 0 && -mu > brake) { brake = -mu; brakeSlip = slip; }
            if (slip > 0 && mu > drive) { drive = mu; driveSlip = slip; }
        }
        for (int i = 0; i <= 60; ++i)
        {
            const Result r = Run(t, height, 0, i * 0.5);
            checkEllipse(r);
            const double mu = std::fabs(r.lateral / r.normal);
            if (mu > lateral) { lateral = mu; angle = i * 0.5; }
        }
        const Result locked = Run(t, height, -1, 0);
        const Result combined = Run(t, height, 0.15, 6);
        const Result nominalRoll = Run(t, height, 0, 0);
        double freeLow = 0.0, freeHigh = 0.15;
        for (int i = 0; i < 16; ++i)
        {
            const double mid = (freeLow + freeHigh) * 0.5;
            if (Run(t, height, mid, 0).longitudinal < 0) freeLow = mid; else freeHigh = mid;
        }
        checkEllipse(locked); checkEllipse(combined);
        std::printf("%s load=%.0f brake=%.3f@%.2f drive=%.3f@%.2f locked=%.3f "
            "lateral=%.3f@%.1fdeg combined=(%.3f,%.3f) ellipse=%.3f "
            "nominal_roll=%.3f zero_force_slip=%.4f\n", name, load,
            brake, brakeSlip, drive, driveSlip, -locked.longitudinal / locked.normal,
            lateral, angle, combined.longitudinal / combined.normal,
            combined.lateral / combined.normal, combined.ellipse,
            nominalRoll.longitudinal / nominalRoll.normal, (freeLow + freeHigh) * 0.5);
    }
    return valid;
}

// Compare the rotating brush law at different integration steps and with
// different local sliding limits. The threshold fraction is the load on
// brushes that cross the static limit in that step, not a persistent mode.
bool RotationStudy(const Tire& tire)
{
    const double height = HeightForLoad(tire, 3500.0);
    if (height <= 0) return false;
    const double angle = std::acos(height / tire.radius);
    std::printf("front load=3500N patch_length=%.4fm geometric_free_slip=%.4f\n",
        2 * tire.radius * std::sin(angle), angle / std::sin(angle) - 1);
    for (double dt : { 1.0 / 1500, Dt, 1.0 / 6000, 1.0 / 12000 })
    {
        for (double slip : { -0.12, 0.1, 0.2 })
        {
            const Result r = Run(tire, height, slip, 0, dt);
            std::printf("dt=%.8f slip=%+.2f mu_x=%+.4f threshold_load_fraction=%.4f\n",
                dt, slip, r.longitudinal / r.normal, r.slidingNormal / r.normal);
            if (!std::isfinite(r.ellipse) || r.ellipse > std::max(tire.muStatic, tire.muSlide) + 0.0001)
                return false;
        }
    }
    for (double mu : { 0.8, 0.9, 1.1 })
    {
        if (mu > tire.muStatic) continue;
        Tire candidate = tire;
        candidate.muSlide = mu;
        double peak = 0, peakSlip = 0;
        for (int i = 1; i <= 100; ++i)
        {
            const double slip = -i * 0.005;
            const Result r = Run(candidate, height, slip, 0);
            const double force = -r.longitudinal / r.normal;
            if (force > peak) { peak = force; peakSlip = slip; }
        }
        const Result locked = Run(candidate, height, -1, 0);
        std::printf("local_slide_mu=%.2f brake_peak=%.4f@%.3f locked=%.4f\n",
            mu, peak, peakSlip, -locked.longitudinal / locked.normal);
    }
    return true;
}

// A speed-controlled drum equivalent. The wheel spin is integrated from
// contact torque and the applied axle/brake torque; speed and height are fixed.
bool TorqueStudy(const Tire& tire)
{
    constexpr double speed = 20.0, load = 3500.0;
    const double height = HeightForLoad(tire, load);
    if (height <= 0 || tire.inertia <= 0) return false;
    const double angle = std::acos(height / tire.radius);
    std::array<double, Samples> sinBase{}, cosBase{};
    for (int i = 0; i < Samples; ++i)
    {
        sinBase[i] = std::sin(2 * Pi * i / Samples);
        cosBase[i] = std::cos(2 * Pi * i / Samples);
    }
    std::printf("fixed speed=20m/s load=3500N inertia=%.2fkg_m2\n", tire.inertia);
    for (double torque : { 0.0, 300.0, 700.0, 1000.0, 1150.0, 1250.0,
                            -300.0, -700.0, -1000.0, -1150.0, -1250.0, -1500.0 })
    {
        std::array<Anchor, Samples> anchors{};
        double omega = speed / tire.radius * angle / std::sin(angle), phase = 0;
        double sumSlip = 0, sumForce = 0, sumNormal = 0, sumContactTorque = 0;
        int count = 0;
        for (int step = 0; step < 2400; ++step)
        {
            const double time = step * Dt;
            const double ramp = std::fmin(1.0, std::fmax(0.0, (time - 0.1) / 0.2));
            if (torque >= 0) omega += torque * ramp / tire.inertia * Dt;
            else omega = std::fmax(0.0, omega + torque * ramp / tire.inertia * Dt);
            const double sn = std::sin(phase), cs = std::cos(phase), cz = speed * time;
            double force = 0, normalLoad = 0, contactTorque = 0;
            for (int i = 0; i < Samples; ++i)
            {
                const double sy = sinBase[i] * cs + cosBase[i] * sn;
                const double sz = cosBase[i] * cs - sinBase[i] * sn;
                const double depth = tire.radius * sy - height;
                Anchor& anchor = anchors[i];
                if (depth <= 0) { anchor.hit = false; continue; }
                const double hitZ = height * sz / sy;
                if (!anchor.hit) anchor = { true, 0, cz + hitZ };
                const double normal = std::min(NormalCap / Rows, tire.normal / Rows * depth);
                double f = (anchor.z - (cz + tire.radius * sz)) * tire.longitudinal / Rows;
                if (std::fabs(f) > tire.muStatic * normal)
                {
                    const double slide = std::copysign(tire.muSlide * normal, f);
                    anchor.z += (slide - f) / (tire.longitudinal / Rows);
                    f = slide;
                }
                force += f * Rows;
                normalLoad += normal * Rows;
                contactTorque += (-height * f - hitZ * normal) * Rows;
            }
            omega += contactTorque / tire.inertia * Dt;
            phase = std::fmod(phase + omega * Dt, 2 * Pi);
            if (time >= 0.7)
            {
                sumSlip += tire.radius * omega / speed - 1;
                sumForce += force;
                sumNormal += normalLoad;
                sumContactTorque += contactTorque;
                ++count;
            }
        }
        if (count == 0 || !std::isfinite(sumSlip + sumForce + sumNormal) || sumNormal <= 0) return false;
        std::printf("axle_torque=%+.0fNm slip=%+.4f mu_x=%+.4f contact_torque=%+.1fNm\n",
            torque, sumSlip / count, sumForce / sumNormal, sumContactTorque / count);
    }
    return true;
}
}

int main(int argc, char** argv)
{
    const char* path = argc > 1 ? argv[1] : "Asset/Car/DB06/data.ini";
    Tire front, rear;
    if (!ReadTire(path, "[TIRE_FRONT]", front) || !ReadTire(path, "[TIRE_REAR]", rear))
    {
        std::fprintf(stderr, "Invalid tire configuration: %s\n", path);
        return 1;
    }
    if (argc > 2 && std::string(argv[2]) == "--rotation-study")
        return RotationStudy(front) ? 0 : 1;
    if (argc > 2 && std::string(argv[2]) == "--torque-study")
        return TorqueStudy(front) ? 0 : 1;
    const bool frontOk = Check(front, "front"), rearOk = Check(rear, "rear");
    return frontOk && rearOk ? 0 : 1;
}
