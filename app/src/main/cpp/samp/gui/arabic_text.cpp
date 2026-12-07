#include "arabic_text.h"

#include <cstdint>
#include <vector>

namespace
{
    struct LetterForm
    {
        uint32_t cp;        // кодовая точка буквы
        uint32_t iso;       // изолированная форма
        uint32_t fin;       // конечная (соединяется с предыдущей)
        uint32_t ini;       // начальная (соединяется со следующей)
        uint32_t med;       // средняя
        bool dual;          // соединяется с обеих сторон (есть ini/med)
        bool joinRight;     // соединяется с предыдущей (есть fin)
    };

    // Арабские буквы + персидские پ چ ژ ک گ ی. Формы — Arabic Presentation
    // Forms-B (U+FE70..U+FEFF) и Forms-A для персидских (U+FB50..).
    const LetterForm kLetters[] =
    {
        {0x0621, 0xFE80, 0xFE80, 0,      0,      false, false}, // ء
        {0x0622, 0xFE81, 0xFE82, 0,      0,      false, true }, // آ
        {0x0623, 0xFE83, 0xFE84, 0,      0,      false, true }, // أ
        {0x0624, 0xFE85, 0xFE86, 0,      0,      false, true }, // ؤ
        {0x0625, 0xFE87, 0xFE88, 0,      0,      false, true }, // إ
        {0x0626, 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C, true,  true }, // ئ
        {0x0627, 0xFE8D, 0xFE8E, 0,      0,      false, true }, // ا
        {0x0628, 0xFE8F, 0xFE90, 0xFE91, 0xFE92, true,  true }, // ب
        {0x0629, 0xFE93, 0xFE94, 0,      0,      false, true }, // ة
        {0x062A, 0xFE95, 0xFE96, 0xFE97, 0xFE98, true,  true }, // ت
        {0x062B, 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C, true,  true }, // ث
        {0x062C, 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0, true,  true }, // ج
        {0x062D, 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4, true,  true }, // ح
        {0x062E, 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8, true,  true }, // خ
        {0x062F, 0xFEA9, 0xFEAA, 0,      0,      false, true }, // د
        {0x0630, 0xFEAB, 0xFEAC, 0,      0,      false, true }, // ذ
        {0x0631, 0xFEAD, 0xFEAE, 0,      0,      false, true }, // ر
        {0x0632, 0xFEAF, 0xFEB0, 0,      0,      false, true }, // ز
        {0x0633, 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4, true,  true }, // س
        {0x0634, 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8, true,  true }, // ش
        {0x0635, 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC, true,  true }, // ص
        {0x0636, 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0, true,  true }, // ض
        {0x0637, 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4, true,  true }, // ط
        {0x0638, 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8, true,  true }, // ظ
        {0x0639, 0xFEC9, 0xFECA, 0xFECB, 0xFECC, true,  true }, // ع
        {0x063A, 0xFECD, 0xFECE, 0xFECF, 0xFED0, true,  true }, // غ
        {0x0641, 0xFED1, 0xFED2, 0xFED3, 0xFED4, true,  true }, // ف
        {0x0642, 0xFED5, 0xFED6, 0xFED7, 0xFED8, true,  true }, // ق
        {0x0643, 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC, true,  true }, // ك
        {0x0644, 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0, true,  true }, // ل
        {0x0645, 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4, true,  true }, // م
        {0x0646, 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8, true,  true }, // ن
        {0x0647, 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC, true,  true }, // ه
        {0x0648, 0xFEED, 0xFEEE, 0,      0,      false, true }, // و
        {0x0649, 0xFEEF, 0xFEF0, 0,      0,      false, true }, // ى
        {0x064A, 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4, true,  true }, // ي
        {0x0671, 0xFB50, 0xFB51, 0,      0,      false, true }, // ٱ
        {0x067E, 0xFB56, 0xFB57, 0xFB58, 0xFB59, true,  true }, // پ
        {0x0686, 0xFB7A, 0xFB7B, 0xFB7C, 0xFB7D, true,  true }, // چ
        {0x0698, 0xFB8A, 0xFB8B, 0,      0,      false, true }, // ژ
        {0x06A9, 0xFB8E, 0xFB8F, 0xFB90, 0xFB91, true,  true }, // ک
        {0x06AF, 0xFB92, 0xFB93, 0xFB94, 0xFB95, true,  true }, // گ
        {0x06CC, 0xFBFC, 0xFBFD, 0xFBFE, 0xFBFF, true,  true }, // ی
    };

    // Татвиль: тянется, но собственных форм не имеет.
    const LetterForm kTatweel = {0x0640, 0x0640, 0x0640, 0x0640, 0x0640, true, true};

    const LetterForm* FindLetter(uint32_t cp)
    {
        for (const auto& l : kLetters)
            if (l.cp == cp) return &l;
        return nullptr;
    }

    bool IsTatweel(uint32_t cp) { return cp == 0x0640; }

    bool IsDiacritic(uint32_t cp)
    {
        return (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670;
    }

    bool IsArabicPunct(uint32_t cp)
    {
        return cp == 0x060C || cp == 0x061B || cp == 0x061F || cp == 0x060D;
    }

    bool IsArabicDigit(uint32_t cp)
    {
        return (cp >= 0x0660 && cp <= 0x0669) || (cp >= 0x06F0 && cp <= 0x06F9);
    }

    bool IsArabicLetter(uint32_t cp)
    {
        return FindLetter(cp) != nullptr || IsTatweel(cp);
    }

    bool Decode(const std::string& s, std::vector<uint32_t>& out)
    {
        out.clear();
        out.reserve(s.size());
        size_t i = 0;
        while (i < s.size())
        {
            unsigned char c = (unsigned char)s[i];
            uint32_t cp = 0;
            int len = 0;
            if (c < 0x80) { cp = c; len = 1; }
            else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; len = 2; }
            else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; len = 3; }
            else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; len = 4; }
            else return false;

            if (i + (size_t)len > s.size()) return false;
            for (int k = 1; k < len; ++k)
            {
                unsigned char cc = (unsigned char)s[i + k];
                if ((cc & 0xC0) != 0x80) return false;
                cp = (cp << 6) | (cc & 0x3F);
            }
            out.push_back(cp);
            i += (size_t)len;
        }
        return true;
    }

    void Append(std::string& s, uint32_t cp)
    {
        if (cp < 0x80)
        {
            s.push_back((char)cp);
        }
        else if (cp < 0x800)
        {
            s.push_back((char)(0xC0 | (cp >> 6)));
            s.push_back((char)(0x80 | (cp & 0x3F)));
        }
        else if (cp < 0x10000)
        {
            s.push_back((char)(0xE0 | (cp >> 12)));
            s.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            s.push_back((char)(0x80 | (cp & 0x3F)));
        }
        else
        {
            s.push_back((char)(0xF0 | (cp >> 18)));
            s.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
            s.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            s.push_back((char)(0x80 | (cp & 0x3F)));
        }
    }

    enum Cls { CLS_NEUTRAL, CLS_RTL, CLS_LTR };

    Cls Classify(uint32_t cp)
    {
        if (IsArabicLetter(cp) || IsArabicPunct(cp)) return CLS_RTL;
        if (IsArabicDigit(cp)) return CLS_LTR;
        if (cp < 0x80)
        {
            if ((cp >= '0' && cp <= '9') || (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z'))
                return CLS_LTR;
            return CLS_NEUTRAL;
        }
        // буквы неарабских письменностей (кириллица, латиница с диакритикой)
        if ((cp >= 0x00C0 && cp <= 0x024F) || (cp >= 0x0370 && cp <= 0x04FF))
            return CLS_LTR;
        return CLS_NEUTRAL;
    }

    struct Run
    {
        Cls cls;
        size_t begin;
        size_t end;
    };

    const LetterForm* PrevLetter(const std::vector<uint32_t>& cps, size_t i, size_t b)
    {
        size_t k = i;
        while (k > b)
        {
            --k;
            if (IsDiacritic(cps[k])) continue;
            const LetterForm* f = FindLetter(cps[k]);
            if (f) return f;
            if (IsTatweel(cps[k])) return &kTatweel;
            return nullptr;
        }
        return nullptr;
    }

    const LetterForm* NextLetter(const std::vector<uint32_t>& cps, size_t i, size_t e)
    {
        size_t k = i + 1;
        while (k < e)
        {
            if (IsDiacritic(cps[k])) { ++k; continue; }
            const LetterForm* f = FindLetter(cps[k]);
            if (f) return f;
            if (IsTatweel(cps[k])) return &kTatweel;
            return nullptr;
        }
        return nullptr;
    }

    // Шейпинг одного RTL-прогона. Порядок остаётся логическим — разворот
    // делает вызывающий (Shape).
    std::vector<uint32_t> ShapeRun(const std::vector<uint32_t>& cps, size_t b, size_t e)
    {
        std::vector<uint32_t> out;
        out.reserve(e - b);

        for (size_t i = b; i < e; )
        {
            const uint32_t cp = cps[i];

            if (IsDiacritic(cp))
            {
                out.push_back(cp);
                ++i;
                continue;
            }

            const LetterForm* f = FindLetter(cp);
            if (f == nullptr)
            {
                out.push_back(cp);
                ++i;
                continue;
            }

            const LetterForm* prev = PrevLetter(cps, i, b);
            const bool prevConnects = prev != nullptr && prev->dual;

            // ل + ا/آ/أ/إ — лигатура, алеф поглощается
            if (cp == 0x0644 && i + 1 < e)
            {
                uint32_t lig = 0;
                switch (cps[i + 1])
                {
                    case 0x0627: lig = prevConnects ? 0xFEFC : 0xFEFB; break; // لا
                    case 0x0622: lig = prevConnects ? 0xFEF6 : 0xFEF5; break; // لآ
                    case 0x0623: lig = prevConnects ? 0xFEF8 : 0xFEF7; break; // لأ
                    case 0x0625: lig = prevConnects ? 0xFEFA : 0xFEF9; break; // لإ
                    default: break;
                }
                if (lig != 0)
                {
                    out.push_back(lig);
                    i += 2;
                    continue;
                }
            }

            const LetterForm* next = NextLetter(cps, i, e);
            const bool nextConnects = next != nullptr && next->joinRight;

            uint32_t form;
            if (f->dual && prevConnects && nextConnects) form = f->med;
            else if (prevConnects && f->joinRight) form = f->fin;
            else if (f->dual && nextConnects) form = f->ini;
            else form = f->iso;

            out.push_back(form != 0 ? form : cp);
            ++i;
        }
        return out;
    }
}

bool ArabicText::HasArabic(const std::string& utf8)
{
    std::vector<uint32_t> cps;
    if (!Decode(utf8, cps)) return false;
    for (auto cp : cps)
        if (IsArabicLetter(cp)) return true;
    return false;
}

std::string ArabicText::Shape(const std::string& utf8)
{
    std::vector<uint32_t> cps;
    if (!Decode(utf8, cps) || cps.empty()) return utf8;

    bool hasArabic = false;
    for (auto cp : cps)
        if (IsArabicLetter(cp)) { hasArabic = true; break; }
    if (!hasArabic) return utf8;

    // базовая направленность — первая сильная буква
    Cls base = CLS_LTR;
    for (auto cp : cps)
    {
        Cls c = Classify(cp);
        if (c != CLS_NEUTRAL) { base = c; break; }
    }

    // нейтральные (пробелы, знаки) получают класс соседней сильной группы
    std::vector<Cls> cls(cps.size());
    for (size_t i = 0; i < cps.size(); ++i) cls[i] = Classify(cps[i]);

    Cls last = CLS_NEUTRAL;
    for (size_t i = 0; i < cps.size(); ++i)
    {
        if (cls[i] == CLS_NEUTRAL) { if (last != CLS_NEUTRAL) cls[i] = last; }
        else last = cls[i];
    }
    Cls next = CLS_NEUTRAL;
    for (size_t i = cps.size(); i-- > 0; )
    {
        if (cls[i] == CLS_NEUTRAL) cls[i] = (next != CLS_NEUTRAL) ? next : base;
        else next = cls[i];
    }

    std::vector<Run> runs;
    for (size_t i = 0; i < cps.size(); )
    {
        size_t j = i;
        while (j < cps.size() && cls[j] == cls[i]) ++j;
        runs.push_back({cls[i], i, j});
        i = j;
    }

    std::string out;
    out.reserve(utf8.size());

    auto emitRun = [&](const Run& r)
    {
        std::vector<uint32_t> shaped;
        if (r.cls == CLS_RTL) shaped = ShapeRun(cps, r.begin, r.end);
        else shaped.assign(cps.begin() + r.begin, cps.begin() + r.end);

        if (r.cls == CLS_RTL)
        {
            // визуальный порядок: последняя буква — слева
            for (size_t i = shaped.size(); i-- > 0; ) Append(out, shaped[i]);
        }
        else
        {
            for (auto cp : shaped) Append(out, cp);
        }
    };

    if (base == CLS_RTL)
    {
        // прогоны в обратном порядке, RTL внутри — тоже
        for (size_t i = runs.size(); i-- > 0; ) emitRun(runs[i]);
    }
    else
    {
        for (const auto& r : runs) emitRun(r);
    }

    return out;
}
