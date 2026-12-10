// Reference tests: signals whose answer is known from a formula go through the very code of the firmware
// (dsp.cpp, machine.cpp, norm.h). The tolerances were set before the first run.
//   c++ -O2 -std=c++17 -I main tools/test_reference.cpp main/dsp.cpp main/machine.cpp -o /tmp/ref && /tmp/ref
//   /tmp/ref --md    the same as Markdown tables, for docs/verification.md
// "предел": a known limit of the method; "расхождение": outside the tolerance, known and not fixed yet. Both are
// printed and do not fail the run; a "расхождение" that comes back within its tolerance does (time to move it up).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "dsp.h"
#include "machine.h"
#include "norm.h"
#include "sigcheck.h"

static int fails = 0, passed = 0, limits = 0, known_n = 0;
static bool md = false;
static void section(const char *t) {
    if (md) printf("\n### %s\n\n| Что проверяется | Должно быть | Прибор считает | Отклонение | Допуск | Итог |\n|---|---:|---:|---:|---:|---|\n", t);
    else printf("\n== %s ==\n", t);
}
static void row(const std::string &what, const std::string &want, const std::string &got, const std::string &err,
                const std::string &tol, const char *res) {
    if (md) printf("| %s | %s | %s | %s | %s | %s |\n", what.c_str(), want.c_str(), got.c_str(), err.c_str(), tol.c_str(), res);
    else printf("%-8s %s: %s, должно %s (%s, допуск %s)\n", res, what.c_str(), got.c_str(), want.c_str(), err.c_str(), tol.c_str());
}
static std::string f(const char *fmt, double v) { char b[48]; snprintf(b, sizeof(b), fmt, v); return b; }
static void count(bool ok) { if (ok) ++passed; else ++fails; }
// Relative tolerance, %.
static void rel(const std::string &what, double want, double got, double tol, const char *unit = "мм/с") {
    double e = (got / want - 1) * 100;
    bool ok = std::fabs(e) <= tol;   // a NaN fails
    count(ok);
    row(what, f("%.3f ", want) + unit, f("%.3f ", got) + unit, f("%+.2f %%", e), f("±%g %%", tol), ok ? "да" : "**НЕТ**");
}
// Absolute tolerance.
static void abs_(const std::string &what, double want, double got, double tol, const char *unit) {
    bool ok = std::fabs(got - want) <= tol;
    count(ok);
    row(what, f("%.3f ", want) + unit, f("%.3f ", got) + unit, f("%+.3f", got - want), f("±%g", tol), ok ? "да" : "**НЕТ**");
}
static void less(const std::string &what, double got, double lim, const char *unit) {
    bool ok = got <= lim;
    count(ok);
    row(what, "0 " + std::string(unit), f("%.4f ", got) + unit, f("%+.4f", got), f("≤ %g", lim), ok ? "да" : "**НЕТ**");
}
static void is(const std::string &what, const std::string &want, const std::string &got) {
    count(want == got);
    row(what, want, got, "", "точно", want == got ? "да" : "**НЕТ**");
}
static void limit(const std::string &what, double want, double got, const char *unit = "мм/с") {
    ++limits;
    row(what, f("%.3f ", want) + unit, f("%.3f ", got) + unit, want ? f("%+.1f %%", (got / want - 1) * 100) : f("%+.3f", got), "—", "предел");
}

// Was tested, is outside the tolerance, stays so until it is fixed.
static void known(const std::string &what, double want, double got, double tol, const char *unit = "мм/с") {
    double e = (got / want - 1) * 100;
    if (std::fabs(e) <= tol) ++fails; else ++known_n;
    row(what, f("%.3f ", want) + unit, f("%.3f ", got) + unit, f("%+.1f %%", e), f("±%g %%", tol), "**расхождение**");
}

constexpr double PI = 3.14159265358979323846, G = 9806.65;
using Gen = std::function<double(double)>;   // acceleration in g at time t, s
// Peak acceleration in g of a sine with the velocity RMS v (mm/s): a = 2 pi f v sqrt(2).
static double apk(double v, double hz) { return v * std::sqrt(2.0) * 2 * PI * hz / G; }
static Gen sine(double v, double hz, double ph = 0.3) { return [=](double t) { return apk(v, hz) * std::sin(2 * PI * hz * t + ph); }; }
static Gen sum(std::vector<Gen> g) { return [=](double t) { double s = 0; for (auto &x : g) s += x(t); return s; }; }

// As the sensor gives it: digits of 0.122 mg, full scale +-4 g.
static float digit(double g, double range = 4) {
    double lsb = range / 32768, v = std::round(g / lsb);
    return float(std::max(-32768.0, std::min(32767.0, v)) * lsb);
}
struct Run {
    dsp::Analyzer an;
    int n; double fs;
    explicit Run(int n = 4096, double fs = 1600, double f_lo = 10, double max_hz = 740) : n(n), fs(fs) {
        an.configure(n, float(fs), float(f_lo), 1000, 300, float(max_hz), 4);
    }
    // x: the signal under test; y: at rest; z: at rest with gravity. Blocks overlap by a half, as in analysis.cpp.
    const dsp::AxisMetrics &feed(const Gen &g, int blocks = 8, double range = 4, int lost = 0) {
        std::vector<float> b(size_t(n) * 3);
        for (int k = 0; k < blocks; ++k) {
            for (int i = 0; i < n; ++i) {
                int j = k * n / 2 + i + (lost && i >= n / 2 ? lost : 0);
                b[i * 3] = digit(g(j / fs), range);
                b[i * 3 + 1] = digit(0.0);
                b[i * 3 + 2] = digit(1.0);
            }
            an.add_block(b.data());
        }
        return an.axis(0);
    }
};
static double vel(const Gen &g, int n = 4096, double fs = 1600) { return Run(n, fs).feed(g).v_rms_mms; }

int main(int argc, char **argv) {
    md = argc > 1 && !strcmp(argv[1], "--md");
    std::mt19937 rng(7);
    std::normal_distribution<double> gauss(0, 1);

    section("Виброскорость RMS: синус 10 мм/с (с 600 Гц — 5 мм/с, иначе не хватит диапазона ±4 g) на разных частотах (ускорение → скорость)");
    for (double hz : {12.5, 16.0, 24.6, 49.3, 80.0, 99.9, 159.2, 250.0, 420.0, 600.0, 700.0})
        {
        double v = hz < 600 ? 10 : 5;
        rel("синус " + f("%g", hz) + " Гц", v, vel(sine(v, hz)), 2);
    }

    section("Виброскорость RMS: разные амплитуды на 24,6 Гц");
    for (double v : {0.1, 0.28, 0.71, 1.4, 4.5, 11.2, 45.0, 100.0}) rel("синус " + f("%g", v) + " мм/с", v, vel(sine(v, 24.6)), 2);
    rel("1 g пик на 159,155 Гц (эталонная точка калибраторов)", G / (2 * PI * 159.155) / std::sqrt(2.0), vel([](double t) { return std::sin(2 * PI * 159.155 * t); }), 2);

    section("Все длины БПФ и частоты выборки: синус 24,6 Гц, 4,5 мм/с");
    for (int n : {512, 1024, 2048, 4096, 8192}) rel("БПФ " + std::to_string(n), 4.5, vel(sine(4.5, 24.6), n), 2);
    for (double fs : {1584.0, 1594.5, 1616.0}) rel("датчик выдаёт " + f("%g", fs) + " Гц (измерено прибором)", 4.5, vel(sine(4.5, 24.6), 4096, fs), 2);
    {
        const auto &m = Run(4096, 1600).feed(sine(4.5, 24.6));
        abs_("пик синуса 24,6 Гц", 24.6, m.peak_hz, 0.1, "Гц");
    }

    section("БПФ: частота и высота пика, синус 4,5 мм/с");
    {
        const double df = 1600.0 / 4096;
        for (double frac : {0.0, 0.25, 0.5, 0.75}) {
            double hz = (126 + frac) * df;
            Run r;
            const auto &m = r.feed(sine(4.5, hz));
            abs_("частота, " + f("%.3f", hz) + " Гц (между линиями: " + f("%.2f", frac) + ")", hz, m.peak_hz, 0.1, "Гц");
            rel("виброскорость там же", 4.5, m.v_rms_mms, 2);
            if (frac == 0.5) limit("высота линии пика посередине между линиями БПФ (окно Ханна)", 4.5, m.peak_v_mms);
            else if (frac == 0.0) rel("высота линии пика точно на линии БПФ", 4.5, m.peak_v_mms, 2);
        }
        Run r;
        r.feed(sine(4.5, 126.5 * df));
        std::vector<float> e(r.an.bins());
        r.an.energy(0, e.data());
        double all = 0, far = 0;
        for (int k = 1; k < r.an.bins(); ++k) { all += e[k]; if (std::abs(k - 126) > 8) far += e[k]; }
        less("утечка окна дальше 8 линий от пика, доля энергии", far / all, 1e-4, "");
        rel("сумма спектра = ускорение RMS, g", apk(4.5, 126.5 * df) / std::sqrt(2.0), std::sqrt(all), 1, "g");
    }

    section("Единицы: синус 100 Гц, 1 g RMS");
    {
        Run r;
        const auto &m = r.feed([](double t) { return std::sqrt(2.0) * std::sin(2 * PI * 100 * t); });
        rel("ускорение RMS", 1, m.a_rms_g, 1, "g");
        rel("ускорение RMS", 9.80665, m.a_rms_g * 9.80665, 1, "м/с²");
        rel("ускорение, пик", std::sqrt(2.0), m.a_peak_g, 2, "g");
        rel("виброскорость 9806,65 / (2π·100)", 15.608, m.v_rms_mms, 1);
        rel("пик-фактор синуса", std::sqrt(2.0), m.crest, 2, "");
        rel("эксцесс синуса", 1.5, m.kurtosis, 2, "");
        less("ось в покое с тяжестью 1 g: виброскорость", r.an.axis(2).v_rms_mms, 0.001, "мм/с");
    }

    section("Смесь частот и шум");
    {
        Gen mix = sum({sine(4, 24.6), sine(2, 49.2, 1), sine(1, 98.4, 2), sine(0.5, 172.2, 3)});
        double want = std::sqrt(16 + 4 + 1 + 0.25);
        rel("24,6 + 49,2 + 98,4 + 172,2 Гц (4; 2; 1; 0,5 мм/с)", want, vel(mix), 2);
        Gen noisy = [&](double t) { return mix(t) + 0.0034 * gauss(rng); };   // the stick at rest: 3.4 mg
        Run r;
        const auto &m = r.feed(noisy, 16);
        rel("то же с шумом датчика 3,4 мg", want, m.v_rms_mms, 3);
        abs_("главный пик смеси", 24.6, m.peak_hz, 0.1, "Гц");
        Run w;
        double s = 0.02, density = s * s / 800;   // white noise, g^2/Hz
        double th = std::sqrt(density) * G / (2 * PI) * std::sqrt(1 / 10.0 - 1 / 740.0);
        double acc = 0; int cnt = 0;
        Gen white = [&](double) { return s * gauss(rng); };
        w.feed(white, 8);
        for (int k = 0; k < 400; ++k) { w.feed(white, 1); acc += std::pow(w.an.axis(0).v_rms_mms, 2); ++cnt; }
        rel("белый шум 20 мg: по формуле и по прибору (среднее)", th, std::sqrt(acc / cnt), 5);
        rel("белый шум: эксцесс", 3, w.an.axis(0).kurtosis, 8, "");
    }

    section("Полоса 10–1000 Гц: что вне полосы, не должно влиять");
    {
        auto add = [](double v, double g, double hz) { return sum({sine(v, 49.3), [=](double t) { return g * std::sin(2 * PI * hz * t); }}); };
        rel("4,5 мм/с на 49,3 Гц + 5 Гц такой же скорости", 4.5, vel(sum({sine(4.5, 49.3), sine(4.5, 5)})), 2);
        less("один синус 5 Гц, 10 мм/с", vel(sine(10, 5)), 0.05, "мм/с");
        less("качка 0,1 Гц, 0,17 g", vel([](double t) { return 0.17 * std::sin(2 * PI * 0.1 * t); }), 0.05, "мм/с");
        less("один синус 9 Гц, 10 мм/с", vel(sine(10, 9)), 1, "мм/с");
        known("синус на нижней границе: 10 Гц, 10 мм/с", 10, vel(sine(10, 10)), 10);
        rel("синус 11 Гц, 10 мм/с", 10, vel(sine(10, 11)), 10);
        for (int n : {512, 1024}) {
            (n == 512 ? known : rel)("БПФ " + std::to_string(n) + ": 10 мм/с на 12,5 Гц", 10, vel(sine(10, 12.5), n), 10, "мм/с");
            less("БПФ " + std::to_string(n) + ": один синус 5 Гц, 10 мм/с", vel(sine(10, 5), n), 0.5, "мм/с");
        }
        rel("4,5 мм/с + 790 Гц, 0,5 g (выше полосы 740 Гц)", 4.5, vel(add(4.5, 0.5, 790)), 2);
        // Above a half of 1600 Hz the numbers cannot tell the frequency any more: only the filter inside the sensor helps.
        limit("4,5 мм/с + 1500 Гц, 0,1 g, если фильтр датчика его НЕ подавит (видно как 100 Гц)", 4.5, vel(add(4.5, 0.1, 1500)));
        limit("один синус 900 Гц, 0,5 g, если фильтр датчика его НЕ подавит (видно как 700 Гц)", 0.5 * G / (2 * PI * 900) / std::sqrt(2.0), vel([](double t) { return 0.5 * std::sin(2 * PI * 900 * t); }));
        // The filter is 3 dB down at 740 Hz and the device does not make up for it.
        limit("синус 740 Гц, 4,5 мм/с после фильтра датчика (−3 дБ)", 4.5, vel(sine(4.5 * 0.7079, 739)));
    }

    section("Обороты: автопоиск 1× (есть 2× и 3×, шум, линия 2× сети)");
    {
        auto find = [&](double mains, double rpm, double v1, double v2, double v3, machine::Pump p, bool mains_line = true) {
            machine::Tracker tr;
            machine::Output o;
            Run r;
            double fr = rpm / 60;
            Gen g = [&, fr](double t) { return sine(v1, fr)(t) + sine(v2, 2 * fr, 1)(t) + sine(v3, 3 * fr, 2)(t) +
                                        (mains_line ? 0.004 * std::sin(2 * PI * 2 * mains * t) : 0) + 0.0034 * gauss(rng); };
            std::vector<float> e[3];
            for (int k = 0; k < 8; ++k) {
                r.feed(g, 1);
                machine::Input in;
                for (int a = 0; a < 3; ++a) { e[a].resize(r.an.bins()); r.an.energy(a, e[a].data()); in.e[a] = e[a].data(); }
                in.bins = r.an.bins(); in.df = r.an.df(); in.f_hi = r.an.f_hi(); in.enbw = r.an.enbw();
                o = tr.update(p, machine::Vessel(), in);
            }
            return double(o.rpm_hz * 60);
        };
        machine::Pump automatic;
        for (double rpm : {2950.0, 2890.0, 1485.0, 1440.0, 985.0, 955.0, 735.0}) rel("сеть 50 Гц, " + f("%g", rpm) + " об/мин, всё авто", rpm, find(50, rpm, 2, 0.8, 0.4, automatic), 0.5, "об/мин");
        for (double rpm : {3550.0, 3460.0, 1780.0, 1720.0, 1180.0, 1150.0, 885.0}) rel("сеть 60 Гц, " + f("%g", rpm) + " об/мин, всё авто", rpm, find(60, rpm, 2, 0.8, 0.4, automatic), 0.5, "об/мин");
        rel("1475 об/мин, 2× вдвое сильнее 1× (расцентровка)", 1475, find(50, 1475, 1, 2, 0.4, automatic), 0.5, "об/мин");
        machine::Pump vfd; vfd.all_auto = false; vfd.drive = machine::DRIVE_VFD;
        for (double rpm : {1100.0, 1893.0, 2600.0}) rel("частотник, " + f("%g", rpm) + " об/мин", rpm, find(50, rpm, 2, 0.8, 0.4, vfd, false), 0.5, "об/мин");
        machine::Pump man; man.all_auto = false; man.rpm_man = 1490;
        rel("обороты введены вручную: 1490", 1490, find(50, 1440, 2, 0.8, 0.4, man), 0.01, "об/мин");
    }

    section("Зоны: значение чуть ниже, точно на границе и чуть выше");
    {
        struct T { const char *code; int type; float kw; float ab, bc, cd; const char *what; };
        const T t[] = {
            {"p1", 0, 100, 2.5f, 4.0f, 6.6f, "10816-7 кат. I, 100 кВт"}, {"p1", 0, 201, 3.5f, 5.0f, 7.6f, "10816-7 кат. I, 201 кВт"},
            {"p2", 0, 100, 3.2f, 5.1f, 8.5f, "10816-7 кат. II, 100 кВт"}, {"p2", 0, 200, 3.2f, 5.1f, 8.5f, "10816-7 кат. II, ровно 200 кВт"},
            {"p2", 0, 201, 4.2f, 6.1f, 9.5f, "10816-7 кат. II, 201 кВт"},
            {"g1r", 1, 0, 2.3f, 4.5f, 7.1f, "10816-3 гр. 1 жёсткая"}, {"g1f", 1, 0, 3.5f, 7.1f, 11.0f, "10816-3 гр. 1 упругая"},
            {"g2r", 1, 0, 1.4f, 2.8f, 4.5f, "10816-3 гр. 2 жёсткая"}, {"g2f", 1, 0, 2.3f, 4.5f, 7.1f, "10816-3 гр. 2 упругая"},
            {"auto", 0, 30, 3.2f, 5.1f, 8.5f, "авто, центробежный 30 кВт → 10816-7 II"}, {"auto", 3, 30, 3.2f, 5.1f, 8.5f, "авто, другой насос 30 кВт → 10816-7 II"},
            {"auto", 1, 300, 1.4f, 2.8f, 4.5f, "авто, шестерённый 300 кВт → гр. 2"}, {"auto", 1, 301, 2.3f, 4.5f, 7.1f, "авто, шестерённый 301 кВт → гр. 1"},
            {"auto", 2, 30, 1.4f, 2.8f, 4.5f, "авто, винтовой 30 кВт → гр. 2"},
            {"u", 0, 15, 0.71f, 1.8f, 4.5f, "агрегат 15 кВт → 10816-1 класс I"}, {"u", 0, 15.1f, 1.12f, 2.8f, 7.1f, "агрегат 15,1 кВт → класс II"},
            {"u", 0, 75, 1.12f, 2.8f, 7.1f, "агрегат 75 кВт → класс II"}, {"u", 0, 75.1f, 1.8f, 4.5f, 11.2f, "агрегат 75,1 кВт → класс III"}};
        for (auto &x : t) {
            auto n = norm::iso_norm(x.code, uint8_t(x.type), x.kw);
            std::string got, want = "AABB BBCC CCDD";
            char want_s[64], got_s[64];
            const float lim[3] = {x.ab, x.bc, x.cd};
            snprintf(want_s, sizeof(want_s), "%g / %g / %g: A·B·B B·C·C C·D·D", x.ab, x.bc, x.cd);
            snprintf(got_s, sizeof(got_s), "%g / %g / %g:", n.ab, n.bc, n.cd);
            got = got_s;
            for (float l : lim) {
                got += " ";
                for (float v : {std::nextafter(l, 0.0f), l, std::nextafter(l, 100.0f)}) {
                    if (got.back() != ' ') got += "·";
                    got += "ABCD"[norm::zone(v, n.ab, n.bc, n.cd)];
                }
            }
            is(x.what, want_s, got);
        }
        is("«как в настройках» → пределы из настроек", "0", f("%g", norm::iso_norm("set", 0, 30).ab));
        is("0 мм/с → зона A", "A", std::string(1, "ABCD"[norm::zone(0, 1.4f, 2.8f, 4.5f)]));
    }

    section("Отказы датчика");
    {
        Run z;
        const auto &m = z.feed([](double) { return 0.0; });
        less("датчик шлёт одни нули: виброскорость", m.v_rms_mms, 0.001, "мм/с");
        is("…эксцесс и пик-фактор не делятся на ноль", "0 0", f("%g", m.kurtosis) + " " + f("%g", m.crest));
        // Saturation: +-4 g range, a strong low-frequency motion.
        double hz = 100;
        auto hard = [&](double pk) { return [=](double t) { return pk * std::sin(2 * PI * hz * t); }; };
        rel("100 Гц, 3,9 g пик, диапазон ±4 g", 3.9 * G / (2 * PI * hz) / std::sqrt(2.0), vel(hard(3.9)), 2);
        limit("100 Гц, 6 g пик, диапазон ±4 g: датчик упирается в предел", 6 * G / (2 * PI * hz) / std::sqrt(2.0), vel(hard(6)));
        limit("100 Гц, 4 g пик на вертикальной оси (тяжесть 1 g съедает запас)", 4 * G / (2 * PI * hz) / std::sqrt(2.0), vel([&](double t) { return 1 + 4 * std::sin(2 * PI * hz * t); }));
        {
            auto seen = [&](const Gen &g) {
                std::vector<float> b;
                for (int i = 0; i < 4096; ++i) for (int k = 0; k < 3; ++k) b.push_back(digit(k ? 0.0 : g(i / 1600.0)));
                return sigcheck::overloaded(b.data(), 4096, sigcheck::clip_level(4, 0.1221f)) ? "предупреждает" : "молчит";
            };
            is("…о перегрузке при 6 g", "предупреждает", seen(hard(6)));
            is("…при 4 g на вертикальной оси", "предупреждает", seen([&](double t) { return 1 + 4 * std::sin(2 * PI * hz * t); }));
            is("…при 3,9 g, в пределах диапазона", "молчит", seen(hard(3.9)));
            std::vector<float> zero(4096 * 3, 0.0f);
            is("датчик шлёт одно и то же число", "не замер", sigcheck::constant(zero.data(), 4096) ? "не замер" : "замер");
        }
        Run g8;
        rel("100 Гц, 6 g пик, диапазон ±8 g", 6 * G / (2 * PI * hz) / std::sqrt(2.0), g8.feed(hard(6), 8, 8).v_rms_mms, 2);
        Run l;
        limit("потеряны 20 отсчётов в середине каждого блока, 24,6 Гц", 4.5, l.feed(sine(4.5, 24.6), 8, 4, 20).v_rms_mms);
        // One bad number must not stay in the average for good.
        Run nan;
        nan.feed(sine(4.5, 24.6), 4);
        std::vector<float> b(4096 * 3, 0.0f);
        b[300] = NAN;
        nan.an.add_block(b.data());
        nan.feed(sine(4.5, 24.6), 40);
        known("одно NaN, затем 40 чистых блоков", 4.5, nan.an.axis(0).v_rms_mms, 2);
    }

    if (md) printf("\nПроверок с допуском: %d, не прошли: %d. Известных расхождений: %d. Пределов метода: %d.\n", passed + fails, fails, known_n, limits);
    else printf("\nЭталонные тесты: %d проверок, не прошли %d, известных расхождений %d, пределов метода %d\n", passed + fails, fails, known_n, limits);
    return fails ? 1 : 0;
}
