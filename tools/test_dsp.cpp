// Checks the vibration math on a computer with signals whose answer is known.
//   c++ -O2 -std=c++17 -I main tools/test_dsp.cpp main/dsp.cpp main/machine.cpp -o /tmp/test_dsp && /tmp/test_dsp
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "dsp.h"
#include "machine.h"

static int fails = 0;
static void check(const char *what, double got, double want, double tol_rel) {
    bool ok = std::fabs(got - want) <= tol_rel * std::fabs(want) + 1e-6;
    printf("%-52s %10.4f  (ожидалось %10.4f) %s\n", what, got, want, ok ? "OK" : "ОШИБКА");
    if (!ok) ++fails;
}
static void check_true(const char *what, bool ok, const std::string &got = "") {
    printf("%-52s %10s  %s\n", what, got.c_str(), ok ? "OK" : "ОШИБКА");
    if (!ok) ++fails;
}
static void section(const char *t) { printf("\n== %s ==\n", t); }

const float FS = 1600, PI = 3.14159265f;
const int N = 4096;

// Velocity RMS (mm/s) -> peak acceleration (g) of a sine at f.
static float acc_pk(float v_mms, float f) { return v_mms * 2 * PI * f / 9806.65f * std::sqrt(2.0f); }

// Feeds `blocks` blocks of 50 % overlapping data from gen(t, axis) into an analyzer.
static void feed(dsp::Analyzer &an, int blocks, float fs, const std::function<float(double, int)> &gen,
                 const std::function<float(double, int)> *ref = nullptr, float ref_fs = 0) {
    std::vector<float> xyz(N * 3), rxyz(N * 3);
    for (int b = 0; b < blocks; ++b) {
        double t0 = b * (N / 2) / double(fs);
        for (int i = 0; i < N; ++i)
            for (int a = 0; a < 3; ++a) xyz[i * 3 + a] = gen(t0 + i / double(fs), a);
        if (ref) {
            // The reference runs on its own clock (ref_fs): sample it there,
            // then put it on the main grid like the firmware does.
            double p0 = t0 * ref_fs, step = ref_fs / fs;
            int first = int(std::floor(p0)) - 2, cnt = int(std::ceil(p0 + (N - 1) * step)) + 3 - first;
            std::vector<float> raw(cnt * 3);
            for (int i = 0; i < cnt; ++i)
                for (int a = 0; a < 3; ++a) raw[i * 3 + a] = (*ref)((first + i) / double(ref_fs), a);
            dsp::resample3(raw.data(), cnt, p0 - first, step, rxyz.data(), N);
            an.add_block(xyz.data(), rxyz.data());
        } else {
            an.add_block(xyz.data());
        }
    }
}

static machine::Input input_of(const dsp::Analyzer &an, std::vector<float> e[3], int head) {
    machine::Input in;
    for (int a = 0; a < 3; ++a) {
        e[a].resize(an.bins());
        an.energy(a, e[a].data());
        in.e[a] = e[a].data();
    }
    in.bins = an.bins();
    in.df = an.df();
    in.f_lo = 10;
    in.f_hi = an.f_hi();
    in.hf_lo = 300;
    in.enbw = an.enbw();
    in.head = head;
    return in;
}

int main() {
    std::mt19937 rng(1);
    std::normal_distribution<float> gauss(0, 1);

    section("БПФ шумомера (dsp::fft с таблицей поворотов) против прямого ДПФ в double");
    for (int n : {512, 1024, 4096}) {
        std::vector<float> re(n), im(n, 0.f);
        for (int i = 0; i < n; ++i) re[i] = gauss(rng) + std::sin(2 * M_PI * 37.0 * i / n);
        std::vector<double> xr(re.begin(), re.end());
        dsp::fft(re.data(), im.data(), n);
        double worst = 0, mx = 0;
        for (int k = 0; k < n / 2; k += (n >= 4096 ? 7 : 1)) {   // every line for 512/1024, a spread for 4096
            double sr = 0, si = 0;
            for (int i = 0; i < n; ++i) {
                double a = -2 * M_PI * double(k) * i / n;
                sr += xr[i] * std::cos(a), si += xr[i] * std::sin(a);
            }
            worst = std::max(worst, std::hypot(re[k] - sr, im[k] - si));
            mx = std::max(mx, std::hypot(sr, si));
        }
        char what[160];
        snprintf(what, sizeof what, "n=%d: наибольшая ошибка линии / наибольшая линия < 1e-5", n);
        check_true(what, worst / mx < 1e-5, std::to_string(worst / mx));
    }

    section("Базовые показатели (как в 0.1)");
    {
        dsp::Analyzer an;
        an.configure(N, FS, 10, 1000, 300, 740, 4);
        float f1 = 49.3f, a1 = acc_pk(4.5f, f1), f2 = 420.0f, a2 = 0.05f * std::sqrt(2.0f);
        feed(an, 6, FS, [&](double t, int a) {
            float n = 0.0005f * gauss(rng);
            if (a == 0) return float(a1 * std::sin(2 * PI * f1 * t)) + n;
            if (a == 1) return float(a2 * std::sin(2 * PI * f2 * t)) + n;
            return 1.0f + n;
        });
        const auto &x = an.axis(0), &y = an.axis(1), &z = an.axis(2);
        check("X: виброскорость RMS, мм/с", x.v_rms_mms, 4.5, 0.03);
        check("X: частота пика, Гц", x.peak_hz, 49.3, 0.005);
        check("X: амплитуда пика (скорость), мм/с", x.peak_v_mms, 4.5, 0.20);
        check("X: ускорение RMS, g", x.a_rms_g, a1 / std::sqrt(2.0f), 0.02);
        check("X: пик-фактор синуса (√2)", x.crest, std::sqrt(2.0), 0.03);
        check("X: эксцесс синуса (1.5)", x.kurtosis, 1.5, 0.03);
        check("Y: ВЧ-энергия >300 Гц, g", y.hf_rms_g, 0.05, 0.03);
        check("Y: виброскорость RMS, мм/с", y.v_rms_mms, 0.05 * 9806.65 / (2 * PI * 420), 0.03);
        check("Y: частота пика, Гц", y.peak_hz, 420, 0.005);
        check("Z: гравитация убрана, ускорение RMS ≈ шум", z.a_rms_g, 0.0005, 0.15);
        std::vector<float> sp(an.bins());
        an.spectrum(1, sp.data());
        float mx = 0;
        for (float v : sp) mx = std::max(mx, v);
        check("Y: высота линии спектра, g RMS", mx, 0.05, 0.16);
        check("Полоса шума окна Ханна, бинов", an.enbw(), 1.5, 0.001);
    }

    section("Эксцесс");
    {
        // Quiet stick on a table: 3 mg of noise, quantised to the BMI270 step
        // at +-4 g (0.122 mg), 1 g on Z.
        const float lsb = 4.0f / 32768;
        auto quiet = [&](double, int a) { return std::round((0.003f * gauss(rng) + (a == 2 ? 1.0f : 0)) / lsb) * lsb; };
        dsp::Analyzer an;
        an.configure(N, FS, 10, 1000, 300, 740, 4);
        feed(an, 8, FS, quiet);
        check("Белый шум, X: эксцесс ≈ 3", an.axis(0).kurtosis, 3.0, 0.08);
        check("Белый шум, Z (1 g постоянной): эксцесс ≈ 3", an.axis(2).kurtosis, 3.0, 0.08);
        // The 0.1 bug: one knock, then quiet. Averaging m4 and m2 separately
        // made kurtosis climb to thousands while the knock faded out.
        feed(an, 1, FS, [&](double t, int a) { return quiet(t, a) + (std::fmod(t, 0.3) < 0.002 ? 0.8f : 0.0f); });
        float after_knock = an.axis(0).kurtosis;
        feed(an, 4, FS, quiet);
        check_true("Удар: эксцесс блока с ударом > 5", after_knock > 5, std::to_string(after_knock));
        check("После удара 4 тихих блока: эксцесс снова ≈ 3", an.axis(0).kurtosis, 3.0, 0.1);
        // Impacts: kurtosis must rise well above 3 (bearing-like)
        dsp::Analyzer imp;
        imp.configure(N, FS, 10, 1000, 300, 740, 1);
        int i = 0;
        feed(imp, 1, FS, [&](double, int a) {
            if (a) return 0.0f;
            float v = 0.01f * gauss(rng);
            if (i % 160 < 3) v += 0.3f * (i % 160 == 0 ? 1 : 0.5f);
            ++i;
            return v;
        });
        check_true("Удары: эксцесс > 5", imp.axis(0).kurtosis > 5, std::to_string(imp.axis(0).kurtosis));
    }

    // A ship pump: 4-pole motor at 1476 rpm (24.6 Hz) with 2x and 3x, a
    // 100 Hz electromagnetic line, and the main engine (600 rpm, 6 cylinders,
    // 4-stroke: 1x 10 Hz, firing 30 Hz) coming through the hull.
    const float FR = 24.6f;
    auto ship = [&](double t, int a, bool pump, bool engine) {
        float v = 0.0008f * gauss(rng) + (a == 2 ? 1.0f : 0);
        if (pump) {
            float k = a == 0 ? 1.0f : a == 1 ? 0.7f : 0.3f;
            v += k * (acc_pk(2.0f, FR) * std::sin(2 * PI * FR * t) + acc_pk(0.8f, 2 * FR) * std::sin(2 * PI * 2 * FR * t + 1) +
                      acc_pk(0.4f, 3 * FR) * std::sin(2 * PI * 3 * FR * t + 2) + 0.004f * std::sin(2 * PI * 100.0 * t));
        }
        if (engine) {
            float k = a == 2 ? 1.0f : 0.6f;
            v += k * (acc_pk(3.0f, 10.0f) * std::sin(2 * PI * 10.0 * t) + acc_pk(2.5f, 30.0f) * std::sin(2 * PI * 30.0 * t + 0.5) +
                      acc_pk(1.0f, 60.0f) * std::sin(2 * PI * 60.0 * t + 0.2));
        }
        return v;
    };
    machine::Vessel vessel;
    vessel.me.rpm = 600;
    vessel.me.cyl = 6;
    vessel.me.stroke = 4;

    section("Автопоиск оборотов");
    {
        dsp::Analyzer an;
        an.configure(N, FS, 10, 1000, 300, 740, 4);
        machine::Tracker tr;
        machine::Pump pump;   // "всё авто"
        machine::Output o;
        std::vector<float> e[3];
        for (int r = 0; r < 6; ++r) {
            feed(an, 1, FS, [&](double t, int a) { return ship(t + r * 1.28, a, true, true); });
            o = tr.update(pump, vessel, input_of(an, e, 0));
        }
        check("Обороты насоса (авто), Гц", o.rpm_hz, FR, 0.002);
        check_true("Источник: авто, уверенность ≥ 0.4", o.rpm_src == machine::RPM_AUTO && o.rpm_conf >= 0.4f,
                   std::to_string(o.rpm_conf));
        check_true("Сеть найдена: 50 Гц по линии 100 Гц", std::lround(o.mains_hz) == 50 && o.mains_src == 1,
                   std::to_string(o.mains_hz));
        int n_me = 0;
        for (auto &l : o.lines) if (l.kind == machine::LINE_FOREIGN && l.label.rfind("ГД", 0) == 0) ++n_me;
        check_true("Линии ГД подписаны (1×, 0.5×, вспышки…)", n_me >= 5, std::to_string(n_me));
        // Without the main engine typed in, its 30 Hz firing line must not be
        // taken for the pump (it is outside every slip range anyway).
        machine::Tracker tr2;
        machine::Vessel none;
        for (int r = 0; r < 6; ++r) o = tr2.update(pump, none, input_of(an, e, 0));
        check("Без данных о судне: обороты, Гц", o.rpm_hz, FR, 0.002);
        // Nominal +-6 %, and a typed-in value overrides.
        machine::Pump nom;
        nom.all_auto = false;
        nom.rpm_nom = 1450;
        machine::Tracker tr3;
        for (int r = 0; r < 4; ++r) o = tr3.update(nom, vessel, input_of(an, e, 0));
        check("По номиналу 1450 ±6 %: обороты, Гц", o.rpm_hz, FR, 0.002);
        machine::Pump man = nom;
        man.rpm_man = 1490;
        o = tr3.update(man, vessel, input_of(an, e, 0));
        check_true("Ручные обороты переопределяют", std::fabs(o.rpm_hz * 60 - 1490) < 0.01f && o.rpm_src == machine::RPM_MANUAL);
        // 60 Hz ship: 2-pole motor at 3540 rpm (59 Hz) with a 120 Hz line.
        dsp::Analyzer a60;
        a60.configure(N, FS, 10, 1000, 300, 740, 4);
        machine::Tracker t60;
        for (int r = 0; r < 6; ++r) {
            feed(a60, 1, FS, [&](double t, int a) {
                double tt = t + r * 1.28;
                return 0.0008f * gauss(rng) + (a == 0 ? acc_pk(1.5f, 59.0f) * float(std::sin(2 * PI * 59.0 * tt)) +
                                                            acc_pk(0.5f, 118.0f) * float(std::sin(2 * PI * 118.0 * tt)) +
                                                            0.005f * float(std::sin(2 * PI * 120.0 * tt))
                                                      : 0.0f);
            });
            o = t60.update(pump, none, input_of(a60, e, 0));
        }
        check_true("Сеть 60 Гц по линии 120 Гц", std::lround(o.mains_hz) == 60, std::to_string(o.mains_hz));
        check("60 Гц, 2 полюса: обороты, Гц", o.rpm_hz, 59.0, 0.002);
    }

    // The new checks draw their own noise: the checks below keep theirs.
    std::mt19937 rng_new(7);
    section("Переменная скорость (частотник, инвертор)");
    {
        // Inverter compressor at 37 Hz (2220 rpm): far from any synchronous speed.
        const float F = 37.0f;
        auto comp = [&](double t, int a) {
            float k = a == 2 ? 1.0f : 0.5f;
            return 0.0008f * gauss(rng_new) + k * (acc_pk(1.2f, F) * float(std::sin(2 * PI * F * t)) +
                                               acc_pk(0.5f, 2 * F) * float(std::sin(2 * PI * 2 * F * t + 0.3)) +
                                               acc_pk(0.3f, 3 * F) * float(std::sin(2 * PI * 3 * F * t + 0.7)) +
                                               acc_pk(0.4f, 6 * F) * float(std::sin(2 * PI * 6 * F * t + 1.1)));
        };
        dsp::Analyzer an;
        an.configure(N, FS, 10, 1000, 300, 740, 4);
        std::vector<float> e[3];
        machine::Vessel none;
        machine::Pump autop;   // "всё авто": near synchronous speeds nothing, then any speed
        machine::Tracker ta;
        machine::Output o;
        std::vector<float> seen;
        for (int r = 0; r < 7; ++r) {
            feed(an, 1, FS, [&](double t, int a) { return comp(t + r * 1.28, a); });
            o = ta.update(autop, none, input_of(an, e, 2));
            seen.push_back(o.rpm_hz);
        }
        check_true("Авто: первые 2 результата оборотов ещё нет (подтверждение 3 раза)", seen[0] == 0 && seen[1] == 0,
                   std::to_string(seen[0]) + " " + std::to_string(seen[1]));
        check("Авто: инвертор 37 Гц найден, Гц", o.rpm_hz, F, 0.003);
        machine::Pump vfd;
        vfd.all_auto = false;
        vfd.drive = machine::DRIVE_VFD;
        vfd.rpm_nom = 2900;   // nameplate of the motor: means nothing on a converter
        machine::Tracker tv;
        for (int r = 0; r < 5; ++r) o = tv.update(vfd, none, input_of(an, e, 2));
        check("Привод «частотник»: 37 Гц, Гц", o.rpm_hz, F, 0.003);
        machine::Pump mains = vfd;
        mains.drive = machine::DRIVE_MAINS;
        mains.rpm_nom = 0;
        mains.poles = 2;
        machine::Tracker tm;
        for (int r = 0; r < 5; ++r) o = tm.update(mains, none, input_of(an, e, 2));
        check_true("Привод «от сети», 2 полюса: 37 Гц не выдаётся за обороты", o.rpm_hz == 0, std::to_string(o.rpm_hz));
        // Strong 2x (misalignment): the speed is still 1x.
        dsp::Analyzer a2;
        a2.configure(N, FS, 10, 1000, 300, 740, 4);
        machine::Tracker t2;
        for (int r = 0; r < 7; ++r) {
            feed(a2, 1, FS, [&](double t, int a) {
                double tt = t + r * 1.28;
                return 0.0008f * gauss(rng_new) + (a == 0 ? acc_pk(0.6f, F) * float(std::sin(2 * PI * F * tt)) +
                                                            acc_pk(1.5f, 2 * F) * float(std::sin(2 * PI * 2 * F * tt)) +
                                                            acc_pk(0.4f, 4 * F) * float(std::sin(2 * PI * 4 * F * tt))
                                                      : 0.0f);
            });
            o = t2.update(autop, none, input_of(a2, e, 0));
        }
        check("Сильная 2×: обороты = 1×, Гц", o.rpm_hz, F, 0.003);
        // A quiet table with knocks now and then: no speed out of nothing.
        dsp::Analyzer aq;
        aq.configure(N, FS, 10, 1000, 300, 740, 4);
        machine::Tracker tq;
        int found = 0;
        for (int r = 0; r < 20; ++r) {
            feed(aq, 1, FS, [&](double t, int a) {
                double tt = t + r * 1.28, d = std::fmod(tt, 3.7);
                return 0.003f * gauss(rng_new) + (d < 0.05 ? 0.05f * float(std::exp(-d * 60) * std::sin(2 * PI * 23 * d)) : 0.0f);
            });
            found += tq.update(autop, none, input_of(aq, e, 0)).rpm_hz > 0;
        }
        check_true("Спокойный стол со стуками: оборотов нет", found == 0, std::to_string(found) + " из 20");
    }

    section("Главный пик не прыгает между близкими линиями");
    {
        // 1x and 6x of nearly equal velocity, taking turns at the top (both on a
        // bin, so that the window does not favour one of them).
        const float F = 124 * FS / N;   // 48.44 Hz
        dsp::Analyzer an;
        an.configure(N, FS, 10, 1000, 300, 740, 2);
        std::vector<float> e[3];
        machine::Vessel none;
        machine::Pump autop;
        machine::Tracker tr;
        std::vector<float> peaks;
        for (int r = 0; r < 12; ++r) {
            float v6 = r % 2 ? 1.06f : 0.94f;   // 6x a little above, then a little below 1x
            feed(an, 2, FS, [&](double t, int a) {
                double tt = t + r * 2.56;
                return 0.0008f * gauss(rng_new) + (a == 2 ? acc_pk(1.0f, F) * float(std::sin(2 * PI * F * tt)) +
                                                            acc_pk(v6, 6 * F) * float(std::sin(2 * PI * 6 * F * tt))
                                                      : 0.0f);
            });
            peaks.push_back(tr.update(autop, none, input_of(an, e, 2)).peak_hz);
        }
        int changes = 0;
        for (size_t i = 3; i < peaks.size(); ++i) changes += std::fabs(peaks[i] - peaks[i - 1]) > 1;
        check_true("Пик не меняется при разнице меньше 15 %", changes == 0, std::to_string(changes) + " смен");
        // A line that really grows takes over after 3 results.
        float last = 0;
        int took = -1;
        for (int r = 0; r < 6; ++r) {
            feed(an, 2, FS, [&](double t, int a) {
                double tt = t + (12 + r) * 2.56;
                return 0.0008f * gauss(rng_new) + (a == 2 ? acc_pk(1.0f, F) * float(std::sin(2 * PI * F * tt)) +
                                                            acc_pk(2.0f, 6 * F) * float(std::sin(2 * PI * 6 * F * tt))
                                                      : 0.0f);
            });
            last = tr.update(autop, none, input_of(an, e, 2)).peak_hz;
            if (took < 0 && std::fabs(last - 6 * F) < 1) took = r;
        }
        check("Выросшая вдвое линия становится главным пиком, Гц", last, 6 * F, 0.005);
        check_true("…не раньше 3-го результата", took >= 2, std::to_string(took));
    }

    section("Чужие линии");
    {
        dsp::Analyzer both, pump_only;
        both.configure(N, FS, 10, 1000, 300, 740, 4);
        pump_only.configure(N, FS, 10, 1000, 300, 740, 4);
        std::mt19937 keep = rng;
        feed(both, 6, FS, [&](double t, int a) { return ship(t, a, true, true); });
        rng = keep;
        feed(pump_only, 6, FS, [&](double t, int a) { return ship(t, a, true, false); });
        machine::Tracker tr;
        machine::Pump pump;
        machine::Output o;
        std::vector<float> e[3];
        for (int r = 0; r < 4; ++r) o = tr.update(pump, vessel, input_of(both, e, 0));
        check("Виброскорость насоса без чужих линий, мм/с", o.v_pump[0], pump_only.axis(0).v_rms_mms, 0.05);
        check_true("Общая виброскорость больше (ГД мешает)", both.axis(0).v_rms_mms > 1.3f * o.v_pump[0],
                   std::to_string(both.axis(0).v_rms_mms));
        check("Главный пик без чужих линий = 1× насоса, Гц", o.peak_hz, FR, 0.01);
        check("1× насоса, мм/с", o.o1_v, 2.0, 0.2);
        // Main engine speed typed 2 % wrong: found in the spectrum.
        machine::Vessel off = vessel;
        off.me.rpm = 612;
        machine::Tracker tr2;
        for (int r = 0; r < 12; ++r) o = tr2.update(pump, off, input_of(both, e, 0));
        check("Обороты ГД уточнены по спектру (612 → 600)", 612 * o.me_scale, 600, 0.004);
        check("…и чужие линии снова вычтены, мм/с", o.v_pump[0], pump_only.axis(0).v_rms_mms, 0.05);
    }

    section("Подавление по второму датчику (когерентность)");
    {
        // Foundation (reference, internal sensor, its own clock 1597 Hz):
        // engine lines + broadband hull noise. The pump bearing (main,
        // external, 1600 Hz) sees the same, filtered and scaled, plus its own
        // 1x and its own noise.
        // Hull noise, 3 kHz grid, low-passed below 500 Hz (real sensors have
        // anti-alias filters; white noise up to 1.5 kHz would alias
        // differently in the two sensors and look incoherent).
        std::vector<float> white(40 * 4096 + 1200), hull(white.size());
        for (auto &h : white) h = 0.012f * gauss(rng);
        const int T = 31;
        for (size_t i = T; i + T < white.size(); ++i) {
            double acc = 0;
            for (int j = -T; j <= T; ++j) {
                double x = 2 * 500.0 / 3000.0 * j, sinc = j ? std::sin(PI * x) / (PI * x) : 1.0;
                acc += white[i + j] * 2 * 500.0 / 3000.0 * sinc * (0.54 + 0.46 * std::cos(PI * j / T));
            }
            hull[i] = float(acc);
        }
        auto hull_at = [&](double t) {   // band-limited noise, interpolated
            double p = t * 3000.0 + 40;
            int i = int(p);
            float f = float(p - i);
            return hull[i] * (1 - f) + hull[i + 1] * f;
        };
        auto found = [&](double t, int a) -> float {
            float k = a == 0 ? 1.0f : a == 1 ? 0.5f : 0.2f;
            return k * (acc_pk(3.0f, 30.0f) * float(std::sin(2 * PI * 30.0 * t)) + acc_pk(1.5f, 87.0f) * float(std::sin(2 * PI * 87.0 * t + 1)) +
                        hull_at(t));
        };
        std::function<float(double, int)> ref = [&](double t, int a) { return found(t, a) + 0.0003f * gauss(rng); };
        auto main = [&](double t, int a) -> float {
            float own = a == 0 ? acc_pk(2.0f, FR) * float(std::sin(2 * PI * FR * t)) : 0.0f;
            // same hull vibration arrives 0.4 ms later, 1.6x stronger, mixed axes
            float tr = 1.6f * found(t - 0.0004, a) + 0.3f * found(t - 0.0004, (a + 1) % 3);
            return own + tr + 0.0004f * gauss(rng);
        };
        dsp::Analyzer an;
        an.configure(N, FS, 10, 1000, 300, 740, 4);
        feed(an, 40, FS, main, &ref, 1597.0f);
        std::vector<float> g(an.bins()), e(an.bins()), c(an.bins());
        an.coherence(0, g.data());
        an.energy(0, e.data());
        an.cleaned_energy(0, c.data());
        auto at = [&](const std::vector<float> &v, float f) {
            int k = int(std::lround(f / an.df()));
            return std::max({v[k - 1], v[k], v[k + 1]});
        };
        check_true("Когерентность на 30 Гц (ГД через корпус) > 0.9", at(g, 30) > 0.9f, std::to_string(at(g, 30)));
        check_true("Когерентность на 1× насоса < 0.2", at(g, FR) < 0.2f, std::to_string(at(g, FR)));
        check_true("Линия 30 Гц в очищенном спектре ослаблена > 10×", at(e, 30) / at(c, 30) > 100,
                   std::to_string(std::sqrt(at(e, 30) / at(c, 30))));
        check("1× насоса в очищенном спектре сохранён", std::sqrt(at(c, FR) / at(e, FR)), 1.0, 0.1);
        check_true("Широкополосный шум корпуса ослаблен (200–400 Гц)", [&] {
            double se = 0, sc = 0;
            for (int k = int(200 / an.df()); k < int(400 / an.df()); ++k) { se += e[k]; sc += c[k]; }
            printf("   очищено/исходно 200–400 Гц: %.3f\n", sc / se);
            return sc < 0.3 * se;
        }());
        // Without a common source coherence stays near 0 (bias corrected).
        dsp::Analyzer ind;
        ind.configure(N, FS, 10, 1000, 300, 740, 4);
        std::function<float(double, int)> noise = [&](double, int) { return 0.003f * gauss(rng); };
        feed(ind, 40, FS, [&](double, int) { return 0.003f * gauss(rng); }, &noise, 1597.0f);
        ind.coherence(0, g.data());
        double mean = 0;
        for (int k = 20; k < an.bins() - 20; ++k) mean += g[k];
        mean /= an.bins() - 40;
        check_true("Независимые сигналы: средняя когерентность < 0.08", mean < 0.08, std::to_string(mean));
    }

    section("Передискретизация");
    {
        const int M = 2000;
        std::vector<float> src(M * 3), dst(1000 * 3);
        for (int i = 0; i < M; ++i)
            for (int a = 0; a < 3; ++a) src[i * 3 + a] = float(std::sin(2 * PI * 100.0 * i / 1597.0 + a));
        dsp::resample3(src.data(), M, 10.3, 1597.0 / 1600.0, dst.data(), 1000);
        double err = 0;
        for (int j = 0; j < 1000; ++j) {
            double t = (10.3 + j * 1597.0 / 1600.0) / 1597.0;
            err = std::max(err, std::fabs(dst[j * 3] - std::sin(2 * PI * 100.0 * t)));
        }
        check_true("Кубическая интерполяция 100 Гц: ошибка < 1 %", err < 0.01, std::to_string(err));
    }

    section("Шестерённый насос");
    {
        // 10 teeth driving, 12 driven, 1476 rpm: GMF 246 Hz, sidebands
        // +-24.6 (driving) and +-20.5 Hz (driven), 2xGMF.
        const float gmf = 10 * FR, f2 = FR * 10 / 12;
        dsp::Analyzer an;
        an.configure(N, FS, 10, 1000, 300, 740, 4);
        feed(an, 6, FS, [&](double t, int a) -> float {
            if (a) return 0.0005f * gauss(rng);
            auto s = [&](float f, float amp) { return amp * std::sqrt(2.0f) * float(std::sin(2 * PI * f * t + f)); };
            return s(FR, 0.01f) + s(gmf, 0.1f) + s(gmf - FR, 0.02f) + s(gmf + FR, 0.02f) + s(gmf - f2, 0.01f) +
                   s(gmf + f2, 0.01f) + s(2 * gmf, 0.03f) + 0.0005f * gauss(rng);
        });
        machine::Pump gp;
        gp.all_auto = false;
        gp.type = machine::PUMP_GEAR;
        gp.rpm_man = FR * 60;
        gp.z1 = 10;
        gp.z2 = 12;
        machine::Tracker tr;
        std::vector<float> e[3];
        machine::Output o = tr.update(gp, machine::Vessel(), input_of(an, e, 0));
        check("GMF, Гц", o.gmf_hz, gmf, 0.001);
        check("Амплитуда GMF, g", o.gmf_a, 0.1, 0.16);
        check("Боковые / GMF", o.sb_ratio, 0.6, 0.12);
        check("2×GMF / GMF", o.gmf2_ratio, 0.3, 0.12);
        bool sb = false, sb2 = false;
        for (auto &l : o.lines) {
            if (l.label == "+1×" && std::fabs(l.hz - (gmf + FR)) < 0.01f) sb = true;
            if (l.label == "−1×вм" && std::fabs(l.hz - (gmf - f2)) < 0.01f) sb2 = true;
        }
        check_true("Метки боковых ведущей и ведомой", sb && sb2);
        gp.z1 = 40;   // GMF 984 Hz: above the BMI270 band
        o = tr.update(gp, machine::Vessel(), input_of(an, e, 0));
        check_true("GMF выше полосы датчика → предупреждение", o.gmf_above);
    }

    section("Подшипник по кВт и оборотам");
    {
        float lo, hi;
        std::string note;
        machine::bearing_orders(15, 1475, "BPFO", lo, hi, &note);
        printf("   15 кВт 1475 об/мин: %s, BPFO %.2f–%.2f×\n", note.c_str(), lo, hi);
        check_true("15 кВт 1475 об/мин → 6309 среди вариантов", note.find("6309") != std::string::npos);
        check_true("BPFO 6309 (3.05×) внутри коридора", lo < 3.05f && hi > 3.05f);
        machine::bearing_orders(0, 1475, "BPFI", lo, hi, nullptr);
        check_true("Без кВт: BPFI 4.2–7.2×", std::fabs(lo - 4.2f) < 1e-3f && std::fabs(hi - 7.2f) < 1e-3f);
    }

    printf(fails ? "\n%d ПРОВЕРОК НЕ ПРОШЛИ\n" : "\nВсе проверки пройдены\n", fails);
    return fails ? 1 : 0;
}
