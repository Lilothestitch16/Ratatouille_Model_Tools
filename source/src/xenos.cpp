// Xbox 360 shader container and microcode decoder.
// Container and instruction layouts follow the public documentation of the Xenia and XenosRecomp (MIT) projects.
#include "xenos.h"

namespace {
u32 be32(const u8* p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3]; }
u32 be16(const u8* p) { return u32(p[0]) << 8 | p[1]; }
u32 bits(u32 v, int at, int n) { return (v >> at) & ((1u << n) - 1); }
const char XYZW[] = "xyzw";
std::string semName(const char* prefix, XenosShader::Semantic s) { return strf("%s%d_%d", prefix, s.usage, s.index); }

struct Decoder {
    XenosShader& S;
    const u8* code;
    size_t words;                                                   // 32-bit words available
    std::map<u32, int> fetchInput;                                  // instruction address -> input location
    std::map<int, std::string> interp;                              // export register -> varying
    std::string out;
    int ind = 1;
    bool keepPs = false;                                            // the next instruction reads the previous scalar result

    u32 word(size_t i) const { if (i >= words) throw std::runtime_error("shader code runs past its end"); return be32(code + 4 * i); }
    void line(const std::string& s) { out += std::string(ind, '\t') + s + "\n"; }
    void open(const std::string& s) { line(s + " {"); ind++; }
    void close() { ind--; line("}"); }
    std::string reg(int i) { S.temps.insert(i); return strf("r%d", i); }
    std::string sampler(int slot) { for (auto& c : S.consts) if (c.set == 3 && c.reg == (S.pixel ? slot : slot - 16)) return c.name; return strf("sampler%d", slot); }
    static std::string mask(int m) { std::string t; for (int i = 0; i < 4; i++) if (m >> i & 1) t += XYZW[i]; return t; }
    static std::string dot(const std::string& m) { return m == "xyzw" ? "" : "." + m; }
    static std::string num(float f) {
        if (std::isnan(f)) return "0.0";
        if (std::isinf(f)) return f < 0 ? "-3.4e38" : "3.4e38";
        std::string s = strf("%.8g", f);
        if (s.find_first_of(".e") == std::string::npos) s += ".0";
        return s;
    }
    static bool reads(const std::string& e, const std::string& r) {
        for (size_t p = e.find(r); p != std::string::npos; p = e.find(r, p + 1)) {
            auto word = [](char c) { return isalnum((unsigned char)c) || c == '_'; };
            if ((p == 0 || !word(e[p - 1])) && (p + r.size() >= e.size() || !word(e[p + r.size()]))) return true;
        }
        return false;
    }

    // ---- fetches ----
    void destination(int r, u32 sw, const std::string& value) {
        std::string d, s;
        std::vector<std::string> consts;
        for (int i = 0; i < 4; i++) {
            u32 c = bits(sw, 3 * i, 3);
            if (c < 4) { d += XYZW[i]; s += XYZW[c]; }
            else if (c < 6) consts.push_back(strf("%s.%c = %s;", reg(r).c_str(), XYZW[i], c == 5 ? "1.0" : "0.0"));
        }
        if (!d.empty()) line(reg(r) + dot(d) + " = " + value + dot(s) + ";");
        for (auto& c : consts) line(c);
    }
    void vertexFetch(u32 a, u32 b, u32 c, u32 addr) {
        bool pred = b >> 31;
        if (pred) open(strf("if (%sp0)", c >> 31 ? "" : "!"));
        auto it = fetchInput.find(addr);
        destination(bits(a, 12, 6), bits(b, 0, 12), it == fetchInput.end() ? "vec4(0.0, 0.0, 0.0, 1.0)" : semName("a", S.inputs[it->second]));
        if (pred) close();
    }
    void textureFetch(u32 a, u32 b, u32 c) {
        u32 op = bits(a, 0, 5), src = bits(a, 5, 6), dst = bits(a, 12, 6), slot = bits(a, 20, 5), sw = bits(a, 26, 6), dim = bits(c, 14, 2);
        bool pred = b >> 31, regLod = bits(b, 29, 1);
        if (pred) open(strf("if (%sp0)", c >> 31 ? "" : "!"));
        auto coord = [&](int n) { std::string s = reg(src) + "."; for (int i = 0; i < n; i++) s += XYZW[bits(sw, 2 * i, 2)]; return s; };
        if (op == 1) {
            S.samplers[slot] = dim == 0 ? 1 : dim;
            auto off = [&](int at) { int v = bits(c, at, 5); return (v >= 16 ? v - 32 : v) * 0.5; };
            std::string uv, name = sampler(slot);
            if (dim == 3) uv = "cubeDir(" + coord(3) + ")";
            else if (dim == 2) uv = coord(3);
            else {
                uv = dim == 0 ? "vec2(" + coord(1) + ", 0.5)" : coord(2);
                double ox = off(16), oy = off(21);
                if (ox != 0 || oy != 0) uv += strf(" + vec2(%g, %g) / vec2(textureSize(%s, 0))", ox, oy, name.c_str());
            }
            int lb = bits(c, 2, 7);
            double bias = (lb >= 64 ? lb - 128 : lb) / 16.0;
            std::string v;
            if (!S.pixel) v = strf("textureLod(%s, %s, 0.0)", name.c_str(), uv.c_str());
            else if (regLod) v = strf("textureLod(%s, %s, texLod)", name.c_str(), uv.c_str());
            else if (bias != 0) v = strf("texture(%s, %s, %g)", name.c_str(), uv.c_str(), bias);
            else v = strf("texture(%s, %s)", name.c_str(), uv.c_str());
            destination(dst, bits(b, 0, 12), v);
        } else if (op == 18) { std::string uv = coord(2); destination(dst, bits(b, 0, 12), "vec4(dFdx(" + uv + "), dFdy(" + uv + "))"); }
        else if (op == 24) { if (S.pixel) line("texLod = " + coord(1) + ";"); }
        else if (op == 25 || op == 26) line("// explicit texture gradients: left to the GPU");
        else throw std::runtime_error(strf("texture fetch opcode %d is not supported", op));
        if (pred) close();
    }

    // ---- ALU ----
    std::string constant(int r, bool relative, bool viaA0) {
        S.floatRegs = std::max(S.floatRegs, r + 1);
        for (auto& c : S.consts) if (c.set == 2 && r >= c.reg && r < c.reg + c.count) {
            if (c.count == 1 && !relative) return c.name;
            return relative ? strf("%s(%d + %s)", c.name.c_str(), r - c.reg, viaA0 ? "a0" : "aL") : strf("%s(%d)", c.name.c_str(), r - c.reg);
        }
        return relative ? strf("c[clamp(%d + %s, 0, C_COUNT - 1)]", r, viaA0 ? "a0" : "aL") : strf("c[%d]", r);
    }
    struct Operand { std::string base; const V4* lit = nullptr; bool abs = false, neg = false; int sw = 0; };
    std::string show(const Operand& o, const int* comps, int n) {   // the chosen source components of an operand
        if (o.lit) {
            std::vector<std::string> v;
            for (int i = 0; i < n; i++) { float f = (&o.lit->x)[comps[i]]; if (o.abs) f = fabsf(f); if (o.neg) f = -f; v.push_back(num(f == 0 ? 0.f : f)); }
            if (n == 1) return v[0];
            bool same = true;
            for (auto& q : v) same &= q == v[0];
            std::string s = strf("vec%d(", n) + v[0];
            if (!same) for (int i = 1; i < n; i++) s += ", " + v[i];
            return s + ")";
        }
        std::string s;
        for (int i = 0; i < n; i++) s += XYZW[comps[i]];
        s = o.base + (n == 4 ? dot(s) : "." + s);
        if (o.abs) s = "abs(" + s + ")";
        return o.neg ? "-" + s : s;
    }
    void alu(u32 a, u32 b, u32 c) {
        const int vdst = bits(a, 0, 6), sdst = bits(a, 8, 6), vmask = bits(a, 16, 4), smask = bits(a, 20, 4), sop = bits(a, 26, 6), vop = bits(c, 24, 5);
        const bool absC = bits(a, 7, 1), sdRel = bits(a, 14, 1), exporting = bits(a, 15, 1), vsat = bits(a, 24, 1), ssat = bits(a, 25, 1);
        const bool viaA0 = bits(b, 29, 1), rel1 = bits(b, 30, 1), rel0 = bits(b, 31, 1), pred = bits(b, 28, 1);
        if (pred) open(strf("if (%sp0)", bits(b, 27, 1) ? "" : "!"));
        const int regs[3] = { int(bits(c, 16, 8)), int(bits(c, 8, 8)), int(bits(c, 0, 8)) };
        const bool isReg[3] = { bool(bits(c, 31, 1)), bool(bits(c, 30, 1)), bool(bits(c, 29, 1)) };
        const bool usesC = vop == 11 || vop == 12 || vop == 13 || vop == 14 || vop == 17;
        Operand op[3];
        int seen = 0;                                               // relative flags belong to the first and second constant operand
        for (int i = 0; i < 3; i++) {
            op[i].neg = bits(b, 26 - i, 1); op[i].sw = int(bits(b, 16 - 8 * i, 8));
            if (i == 2 && !usesC && (sop == 50 || (sop >= 42 && sop <= 47))) { if (sop == 50) continue; }
            if (isReg[i]) { op[i].base = reg(regs[i] & 0x3F); op[i].abs = regs[i] & 0x80; }
            else {
                bool rel = seen++ == 0 ? rel0 : rel1;
                auto l = S.literals.find(regs[i]);
                if (l != S.literals.end() && !rel) op[i].lit = &l->second; else op[i].base = constant(regs[i], rel, viaA0);
                op[i].abs = absC;
            }
        }
        const int vwrite = vmask ? vmask : 1;
        auto vec = [&](int i, int m) {                              // operand components for a write mask
            int k[4], n = 0;
            for (int q = 0; q < 4; q++) if (m >> q & 1) k[n++] = ((op[i].sw >> (2 * q)) + q) & 3;
            return show(op[i], k, n);
        };
        auto sca = [&](const Operand& o, int comp) { comp &= 3; return show(o, &comp, 1); };
        const std::string s0 = sca(op[2], (op[2].sw >> 6) + 3), s1 = sca(op[2], op[2].sw);

        // vector unit: v is an expression of the width of the write mask
        const int wide = vop == 15 || vop == 16 || vop == 17 || vop == 19 || (vop >= 24 && vop <= 27) ? 0 : vwrite;   // 0: scalar result, spread to all components
        const std::string A = vec(0, wide ? vwrite : 15), B = vec(1, wide ? vwrite : 15), C = usesC ? vec(2, wide ? vwrite : 15) : "";
        auto call = [&](const char* f) { return std::string(f) + "(" + A + ", " + B + (usesC ? ", " + C : "") + ")"; };
        std::string v;
        const bool kills = vop >= 24 && vop <= 27, setp = vop >= 20 && vop <= 23;
        switch (vop) {
        case 0: v = A + (B[0] == '-' ? " - " + B.substr(1) : " + " + B); break;
        case 1: v = call("mul"); break;
        case 2: v = A == B ? A : call("max"); break;
        case 29: v = A == B ? A : call("max"); break;
        case 3: v = call("min"); break;
        case 4: v = call("seq"); break;
        case 5: v = call("sgt"); break;
        case 6: v = call("sge"); break;
        case 7: v = call("sne"); break;
        case 8: v = "fract(" + A + ")"; break;
        case 9: v = "trunc(" + A + ")"; break;
        case 10: v = "floor(" + A + ")"; break;
        case 11: v = call("mad"); break;
        case 12: v = call("cndeq"); break;
        case 13: v = call("cndge"); break;
        case 14: v = call("cndgt"); break;
        case 15: v = "dot(" + A + ", " + B + ")"; break;
        case 16: v = "dot(" + vec(0, 7) + ", " + vec(1, 7) + ")"; break;
        case 17: v = "dot(" + vec(0, 3) + ", " + vec(1, 3) + ") + " + vec(2, 1); break;
        case 18: v = "cube(" + vec(0, 15) + ")" + dot(mask(vwrite)); break;
        case 19: v = "max4(" + A + ")"; break;
        case 20: case 21: case 22: case 23: {
            const char* r = vop == 20 ? "==" : vop == 21 ? "!=" : vop == 22 ? ">" : ">=";
            line(strf("pv = %s == 0.0 && %s %s 0.0 ? 0.0 : %s + 1.0;", vec(0, 1).c_str(), vec(1, 1).c_str(), r, vec(0, 1).c_str()));
            line(strf("p0 = %s == 0.0 && %s %s 0.0;", vec(0, 8).c_str(), vec(1, 8).c_str(), r));
            v = "pv";
            break;
        }
        case 24: case 25: case 26: case 27: {
            const char* f = vop == 24 ? "equal" : vop == 25 ? "greaterThan" : vop == 26 ? "greaterThanEqual" : "notEqual";
            line(strf("pv = float(any(%s(%s, %s)));", f, A.c_str(), B.c_str()));
            v = "pv";
            break;
        }
        case 28: v = strf("vec4(1.0, %s * %s, %s, %s)", vec(0, 2).c_str(), vec(1, 2).c_str(), vec(0, 4).c_str(), vec(1, 8).c_str()) + dot(mask(vwrite)); break;
        default: throw std::runtime_error(strf("vector opcode %d is not supported", vop));
        }
        const bool scalarV = !wide || setp;                         // v is a float even when several components are written
        if (vsat) v = "clamp(" + v + ", 0.0, 1.0)";
        auto spread = [&](int m) {                                  // v for the components of m, a subset of vmask
            int n = __builtin_popcount(m), w = __builtin_popcount(vwrite);
            if (scalarV) return n == 1 ? v : strf("vec%d(", n) + v + ")";
            if (m == vwrite) return v;
            std::string s; int k = 0;
            for (int i = 0; i < 4; i++) if (vwrite >> i & 1) { if (m >> i & 1) s += XYZW[k]; k++; }
            return w == 1 ? v : "(" + v + ")." + s;
        };
        if (vop == 29) line("na0 = int(clamp(floor(" + vec(0, 8) + " + 0.5), -256.0, 255.0));");

        // scalar unit
        std::string s;
        const bool haveScalar = sop != 50;
        std::string k0, k1;
        if (sop >= 42 && sop <= 47) {
            Operand r = op[2];
            r.lit = nullptr; r.base = reg((sop & 1) | (int(isReg[2]) << 1) | (op[2].sw & 0x3C)); r.abs = absC;
            Operand q = op[2];
            auto l = S.literals.find(regs[2]);
            q.abs = absC;
            if (l != S.literals.end()) q.lit = &l->second; else { q.lit = nullptr; q.base = constant(regs[2], false, false); }
            k0 = sca(q, (op[2].sw >> 6) + 3); k1 = sca(r, op[2].sw);
        }
        auto plus = [](const std::string& x, const std::string& y) { return y[0] == '-' ? x + " - " + y.substr(1) : x + " + " + y; };
        auto minus = [](const std::string& x, const std::string& y) { return y[0] == '-' ? x + " + " + y.substr(1) : x + " - " + y; };
        switch (sop) {
        case 0: s = plus(s0, s1); break;
        case 1: s = s0 + " + ps"; break;
        case 2: s = "mul(" + s0 + ", " + s1 + ")"; break;
        case 3: case 4: s = "mul(" + s0 + ", ps)"; break;
        case 5: case 23: case 24: s = s0 == s1 ? s0 : "max(" + s0 + ", " + s1 + ")"; break;
        case 6: s = s0 == s1 ? s0 : "min(" + s0 + ", " + s1 + ")"; break;
        case 7: case 35: s = "float(" + s0 + " == 0.0)"; break;
        case 8: case 36: s = "float(" + s0 + " > 0.0)"; break;
        case 9: case 37: s = "float(" + s0 + " >= 0.0)"; break;
        case 10: case 38: s = "float(" + s0 + " != 0.0)"; break;
        case 11: s = "fract(" + s0 + ")"; break;
        case 12: s = "trunc(" + s0 + ")"; break;
        case 13: s = "floor(" + s0 + ")"; break;
        case 14: s = "exp2(" + s0 + ")"; break;
        case 15: case 16: s = "log2s(" + s0 + ")"; break;
        case 17: case 18: case 19: s = "rcp(" + s0 + ")"; break;
        case 20: case 21: case 22: s = "rsqrt(" + s0 + ")"; break;
        case 25: s = minus(s0, s1); break;
        case 26: s = s0 + " - ps"; break;
        case 27: case 28: case 29: case 30: {
            const char* r = sop == 27 ? "==" : sop == 28 ? "!=" : sop == 29 ? ">" : ">=";
            line(strf("np0 = %s %s 0.0;", s0.c_str(), r)); s = "np0 ? 0.0 : 1.0"; break;
        }
        case 31: line("np0 = " + s0 + " == 1.0;"); s = "np0 ? 0.0 : (" + s0 + " == 0.0 ? 1.0 : " + s0 + ")"; break;
        case 32: line("np0 = " + s0 + " - 1.0 <= 0.0;"); s = "np0 ? 0.0 : " + s0 + " - 1.0"; break;
        case 33: line("np0 = false;"); s = "3.4e38"; break;
        case 34: line("np0 = " + s0 + " == 0.0;"); s = "np0 ? 0.0 : " + s0; break;
        case 39: s = "float(" + s0 + " == 1.0)"; break;
        case 40: s = "sqrt(max(" + s0 + ", 0.0))"; break;
        case 42: case 43: s = "mul(" + k0 + ", " + k1 + ")"; break;
        case 44: case 45: s = plus(k0, k1); break;
        case 46: case 47: s = minus(k0, k1); break;
        case 48: s = "sin(" + s0 + ")"; break;
        case 49: s = "cos(" + s0 + ")"; break;
        case 50: break;
        default: throw std::runtime_error(strf("scalar opcode %d is not supported", sop));
        }
        if (haveScalar && ssat) s = "clamp(" + s + ", 0.0, 1.0)";
        if (sop == 23 || sop == 24) line(strf("na0 = int(clamp(floor(%s%s), -256.0, 255.0));", s0.c_str(), sop == 23 ? " + 0.5" : ""));

        // both units read their sources before either writes
        const bool skill = sop >= 35 && sop <= 39;
        std::string vtarget, starget;
        int vm = vmask, sm = smask, one = 0, zero = 0;
        if (exporting) {
            std::string d;
            if (S.pixel) d = vdst == 0 ? "oC0" : "oUnused";
            else if (vdst == 62) d = "oPos";
            else { auto it = interp.find(vdst); d = it == interp.end() ? "oUnused" : it->second; }
            vtarget = starget = d;
            one = vmask & smask; vm = vmask & ~smask; sm = smask & ~vmask; zero = sdRel ? 15 & ~(vmask | smask) : 0;
        } else { if (vmask) vtarget = reg(vdst); if (smask) starget = reg(sdst); }
        std::vector<std::string> vline, sline;
        bool usePs = haveScalar && (keepPs || skill || __builtin_popcount(sm) > 1);
        if (vm) vline.push_back(vtarget + (vm == 15 ? "" : "." + mask(vm)) + " = " + spread(vm) + ";");
        std::string sval = usePs ? "ps" : s;
        for (int i = 0; i < 4; i++) if (haveScalar && (sm >> i & 1)) sline.push_back(strf("%s.%c = ", starget.c_str(), XYZW[i]) + sval + ";");
        for (int i = 0; i < 4; i++) if (!haveScalar && (sm >> i & 1)) sline.push_back(strf("%s.%c = ps;", starget.c_str(), XYZW[i]));
        if (usePs) line("ps = " + s + ";");
        const bool clash = !usePs && !vline.empty() && !sline.empty() && !exporting && reads(s, vtarget);
        if (clash && !reads(v, starget)) { for (auto& l : sline) line(l); for (auto& l : vline) line(l); }
        else if (clash) { line("ps = " + s + ";"); for (auto& l : vline) line(l); for (int i = 0; i < 4; i++) if (sm >> i & 1) line(strf("%s.%c = ps;", starget.c_str(), XYZW[i])); }
        else { for (auto& l : vline) line(l); for (auto& l : sline) line(l); }
        for (int i = 0; i < 4; i++) { if (one >> i & 1) line(strf("%s.%c = 1.0;", vtarget.c_str(), XYZW[i])); if (zero >> i & 1) line(strf("%s.%c = 0.0;", vtarget.c_str(), XYZW[i])); }
        if (sop >= 27 && sop <= 34) line("p0 = np0;");
        if (vop == 29 || sop == 23 || sop == 24) line("a0 = na0;");
        if (S.pixel && kills) line("if (pv != 0.0) discard;");
        if (S.pixel && skill) line("if (ps != 0.0) discard;");
        if (pred) close();
    }

    std::string boolean(int r) { for (auto& c : S.consts) if (c.set == 0 && c.reg == r) return c.name; return strf("b[%d]", r); }
    void run(size_t byteSize) {
        struct Cf { u32 lo, hi; int op; };
        std::vector<Cf> cf;
        size_t end = byteSize / 12;                                 // the first exec address ends the control flow section
        for (size_t i = 0; i < end; i++) {
            u32 a = word(3 * i), b = word(3 * i + 1), c = word(3 * i + 2);
            Cf two[2] = { { a, b & 0xFFFF, 0 }, { (b >> 16) | (c << 16), c >> 16, 0 } };
            for (auto& q : two) {
                q.op = q.hi >> 12 & 15;
                if ((q.op >= 1 && q.op <= 6) || q.op == 13 || q.op == 14) { u32 ad = q.lo & 0xFFF; if (ad) end = std::min(end, size_t(ad)); }
                cf.push_back(q);
            }
        }
        bool simple = true;
        for (auto& q : cf) {
            if (q.op == 9 || q.op == 10) throw std::runtime_error("subroutine calls are not supported");
            if (q.op == 11 && ((q.lo >> 13 & 1) || (q.hi >> 1 & 1))) simple = false;
        }
        if (!simple) throw std::runtime_error("backward jumps are not supported");
        std::map<u32, int> ends;
        for (size_t pc = 0; pc < cf.size(); pc++) {
            for (int n = ends.count(u32(pc)) ? ends[u32(pc)] : 0; n > 0; n--) close();
            const Cf& q = cf[pc];
            switch (q.op) {
            case 7: open(strf("for (aL = 0; aL < i%d.x; aL++)", bits(q.lo, 16, 5))); break;
            case 8: close(); break;
            case 11: {
                bool cond = q.hi >> 10 & 1;                         // jump when the condition holds: run the block otherwise
                if (q.lo >> 14 & 1) open(cond ? "if (!p0)" : "if (p0)");
                else open(strf("if (%s%s)", cond ? "!" : "", boolean(int(bits(q.hi, 2, 8)) & 127).c_str()));
                ends[q.lo & 0x1FFF]++;
                break;
            }
            case 1: case 2: case 3: case 4: case 5: case 6: case 13: case 14: {
                u32 ad = q.lo & 0xFFF, n = q.lo >> 12 & 7, seq = q.lo >> 16 & 0xFFF;
                bool wrap = q.op >= 3 && q.op <= 6;
                bool cond = q.hi >> 10 & 1;
                if (q.op == 3 || q.op == 4) open(strf("if (%s%s)", cond ? "" : "!", boolean(int(bits(q.hi, 2, 8)) & 127).c_str()));
                if (q.op == 5 || q.op == 6) open(cond ? "if (p0)" : "if (!p0)");
                for (u32 i = 0; i < n; i++, seq >>= 2) {
                    u32 a = word(3 * (ad + i)), b = word(3 * (ad + i) + 1), c = word(3 * (ad + i) + 2);
                    if (!(seq & 1)) {
                        keepPs = i + 1 >= n;                        // unknown across blocks: keep it
                        for (u32 k = i + 1, q = seq >> 2; k < n; k++, q >>= 2) if (!(q & 1)) {
                            u32 nx = word(3 * (ad + k)) >> 26;
                            if (nx == 50 && !(word(3 * (ad + k)) >> 20 & 15) && k + 1 < n) continue;    // leaves it alone
                            keepPs = nx == 1 || nx == 3 || nx == 4 || nx == 26 || (nx == 50 && (word(3 * (ad + k)) >> 20 & 15));
                            break;
                        } else if (k + 1 == n) keepPs = true;
                        alu(a, b, c);
                    }
                    else if ((a & 31) == 0) vertexFetch(a, b, c, ad + i);
                    else textureFetch(a, b, c);
                }
                if (wrap) close();
                if (q.op == 2 || q.op == 4 || q.op == 6 || q.op == 14) { if (ind == 1) return; }
                break;
            }
            default: break;                                         // nop, alloc, mark vs fetch done
            }
        }
        while (ind > 1) close();
    }
};
}

XenosShader translateXenos(const u8* asset, size_t size) {
    auto need = [](bool ok, const char* w) { if (!ok) throw std::runtime_error(std::string("Bad shader container: ") + w); };
    need(size > 0x30, "size");
    const u32 start = be32(asset + 4);
    need(start < size - 0x28, "offset");
    const u8* b = asset + start;
    const size_t n = size - start;
    const u32 magic = be32(b), virt = be32(b + 4), ctab = be32(b + 0x10), defs = be32(b + 0x14), sh = be32(b + 0x18);
    need((magic & 0xFFFFFF00) == 0x102A1100 && sh + 0x20 <= n && virt <= n, "header");
    XenosShader S;
    S.pixel = !(magic & 1);
    if (ctab) {
        const size_t t = ctab + 4;
        need(t + 28 <= n, "constant table");
        const u32 cnt = be32(b + t + 12), info = be32(b + t + 16);
        need(t + info + 20ull * cnt <= n, "constant list");
        for (u32 i = 0; i < cnt; i++) {
            const u8* q = b + t + info + 20 * i;
            const size_t no = t + be32(q);
            need(no < n, "constant name");
            S.consts.push_back({ std::string((const char*)b + no, strnlen((const char*)b + no, n - no)), int(be16(q + 4)), int(be16(q + 6)), int(be16(q + 8)), {} });
            const u32 def = be32(q + 16);
            XenosShader::Const& k = S.consts.back();
            if (def && k.set == 2) for (int j = 0; j < 4 * k.count && t + def + 4 * j + 4 <= n; j++) { u32 u = be32(b + t + def + 4 * j); float f; memcpy(&f, &u, 4); k.def.push_back(f); }
        }
    }
    std::string ints;
    std::set<int> haveInt;
    if (defs) {
        size_t p = defs + 0x14;
        while (p + 8 <= n && be32(b + p)) {
            int reg = int(be16(b + p)) - (S.pixel ? 256 : 0), cnt = be16(b + p + 2);
            size_t at = virt + be32(b + p + 4);
            for (int i = 0; i < (cnt + 3) / 4 && at + 16 <= n; i++, at += 16) {
                V4 v;
                for (int k = 0; k < 4; k++) { u32 u = be32(b + at + 4 * k); memcpy(&(&v.x)[k], &u, 4); }
                S.literals[reg + i] = v;
            }
            p += 8;
        }
        p += 4;
        while (p + 4 <= n && be32(b + p)) {
            int reg = (int(be16(b + p)) - 8992) / 4, cnt = be16(b + p + 2);
            for (int i = 0; i < cnt && p + 8 + 4 * i <= n; i++) {
                const u8* q = b + p + 4 + 4 * i;                    // x is the low byte
                ints += strf("const ivec4 i%d = ivec4(%d, %d, %d, %d);\n", reg + i, int(q[3]), int(q[2]), int(int8_t(q[1])), int(q[0]));
                haveInt.insert(reg + i);
            }
            p += 4 + 4 * cnt;
        }
    }
    Decoder D{ S, b + virt + be32(b + sh), (n - std::min<size_t>(n, virt + be32(b + sh))) / 4, {}, {}, "", 1 };
    const u32 ni = be32(b + sh + 0x14) >> 5 & 31;
    if (S.pixel) {
        for (u32 i = 0; i < ni; i++) {
            u32 v = be32(b + sh + 0x20 + 4 * i);
            XenosShader::Semantic s{ int(v >> 4 & 15), int(v & 15) };
            S.varyings.push_back(s);
            D.line(D.reg(int(v >> 8 & 15)) + " = " + semName("v", s) + ";");
        }
    } else {
        const u32 skip = be32(b + sh + 0x18), ne = be32(b + sh + 0x1C);
        need(sh + 0x24 + 4ull * (skip + ne + ni) <= n, "vertex elements");
        const u8* e = b + sh + 0x24 + 4 * skip;
        for (u32 i = 0; i < ne; i++) {
            u32 v = be32(e + 4 * i);
            D.fetchInput[v & 0xFFF] = int(S.inputs.size());
            S.inputs.push_back({ int(v >> 12 & 15), int(v >> 16 & 15) });
        }
        for (u32 i = 0; i < ni; i++) {
            u32 v = be32(e + 4 * (ne + i));
            XenosShader::Semantic s{ int(v >> 4 & 15), int(v & 15) };
            S.varyings.push_back(s);
            D.interp[int(i)] = semName("v", s);
        }
    }
    D.run(be32(b + sh + 4));
    if (D.out.find("c[clamp(") != std::string::npos) for (auto& l : S.literals) S.floatRegs = std::max(S.floatRegs, l.first + 1);   // only needed for relative reads
    for (int i = 0; i < 32; i++) if (!haveInt.count(i) && D.out.find(strf(" i%d.x", i)) != std::string::npos) ints += strf("uniform ivec4 i%d;\n", i);
    S.decls = ints;
    S.body = D.out;
    return S;
}

std::string semanticName(XenosShader::Semantic s) {
    static const char* N[] = { "POSITION", "BLENDWEIGHT", "BLENDINDICES", "NORMAL", "PSIZE", "TEXCOORD", "TANGENT", "BINORMAL", "TESSFACTOR", "POSITIONT", "COLOR", "FOG", "DEPTH", "SAMPLE" };
    return strf("%s%d", s.usage < 14 ? N[s.usage] : "UNKNOWN", s.index);
}

std::string glslSource(const XenosShader& s, const XenosShader& other, const std::function<std::string(XenosShader::Semantic)>& attribute, bool viewer) {
    const char* pre = s.pixel ? "ps" : "vs";
    std::string g = "#version 330 core\n";
    if (viewer && !s.pixel) g += "layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNrm; layout(location=2) in vec4 aTan; layout(location=3) in vec4 aUV;\n"
                                 "layout(location=4) in vec4 aCol; layout(location=5) in ivec4 aJ; layout(location=6) in vec4 aW;\n"
                                 "uniform sampler2D uPal; uniform bool uSkin;\n"
                                 "vec3 posed(vec4 p) { if (!uSkin) return p.xyz; vec3 o = vec3(0.0); for (int i = 0; i < 4; i++) if (aJ[i] >= 0) { int k = aJ[i] * 3;\n"
                                 "\to += aW[i] * vec3(dot(texelFetch(uPal, ivec2(k, 0), 0), p), dot(texelFetch(uPal, ivec2(k + 1, 0), 0), p), dot(texelFetch(uPal, ivec2(k + 2, 0), 0), p)); } return o; }\n";
    if (viewer && s.pixel) g += "uniform vec2 uAlphaTest; uniform float uExposure; uniform vec4 uTint;\n";
    g += strf("#define C_COUNT %d\nuniform vec4 %sC[C_COUNT];\nuniform bool %sB[8];\n", s.floatRegs, pre, pre);
    for (auto& k : s.consts) {
        if (k.set == 2) g += k.count == 1 ? strf("#define %s c[%d]\n", k.name.c_str(), k.reg) : strf("#define %s(i) c[clamp(%d + (i), 0, C_COUNT - 1)]\n", k.name.c_str(), k.reg);
        if (k.set == 0) g += strf("#define %s b[%d]\n", k.name.c_str(), k.reg);
    }
    for (auto& t : s.samplers) {
        std::string name = strf("sampler%d", t.first);
        for (auto& k : s.consts) if (k.set == 3 && k.reg == (s.pixel ? t.first : t.first - 16)) name = k.name;
        g += strf("uniform %s %sS%d;\n#define %s %sS%d\n", t.second == 3 ? "samplerCube" : t.second == 2 ? "sampler3D" : "sampler2D", pre, t.first, name.c_str(), pre, t.first);
    }
    g += s.decls;
    std::set<std::string> done;
    if (s.pixel) {
        for (auto& v : s.varyings) if (done.insert(semName("v", v)).second) g += "in vec4 " + semName("v", v) + ";\n";
        g += "out vec4 fragColor;\n";
    } else {
        for (size_t i = 0; i < s.inputs.size(); i++) {
            std::string n = semName("a", s.inputs[i]);
            if (!done.insert(n).second) continue;
            if (attribute) g += "#define " + n + " " + attribute(s.inputs[i]) + "\n";
            else g += strf("layout(location = %d) in vec4 %s;   // %s\n", int(i), n.c_str(), semanticName(s.inputs[i]).c_str());
        }
        done.clear();
        for (auto* l : { &s.varyings, &other.varyings }) for (auto& v : *l) if (done.insert(semName("v", v)).second) g += "out vec4 " + semName("v", v) + ";\n";
    }
    // Xenos arithmetic: 0 * anything is 0, reciprocals of 0 stay finite
    g += "\nfloat mul(float a, float b) { return a == 0.0 || b == 0.0 ? 0.0 : a * b; }\nfloat mad(float a, float b, float c) { return mul(a, b) + c; }\n"
         "float seq(float a, float b) { return float(a == b); }\nfloat sne(float a, float b) { return float(a != b); }\n"
         "float sgt(float a, float b) { return float(a > b); }\nfloat sge(float a, float b) { return float(a >= b); }\n"
         "float cndeq(float a, float b, float c) { return a == 0.0 ? b : c; }\nfloat cndge(float a, float b, float c) { return a >= 0.0 ? b : c; }\nfloat cndgt(float a, float b, float c) { return a > 0.0 ? b : c; }\n";
    for (const char* f : { "mul", "mad", "seq", "sne", "sgt", "sge", "cndeq", "cndge", "cndgt" }) {
        if (s.body.find(std::string(f) + "(") == std::string::npos) continue;
        bool three = f[0] == 'c' || !strcmp(f, "mad");
        for (int w = 2; w <= 4; w++) {
            g += strf("vec%d %s(vec%d a, vec%d b%s) { return vec%d(", w, f, w, w, three ? strf(", vec%d c", w).c_str() : "", w);
            for (int k = 0; k < w; k++) g += strf("%s%s(a.%c, b.%c%s)", k ? ", " : "", f, XYZW[k], XYZW[k], three ? strf(", c.%c", XYZW[k]).c_str() : "");
            g += "); }\n";
        }
    }
    g += "float rcp(float x) { return x == 0.0 ? 3.4e38 : clamp(1.0 / x, -3.4e38, 3.4e38); }\nfloat rsqrt(float x) { return x <= 0.0 ? 3.4e38 : inversesqrt(x); }\n"
         "float log2s(float x) { return x <= 0.0 ? -3.4e38 : log2(x); }\nfloat max4(vec4 v) { return max(max(v.x, v.y), max(v.z, v.w)); }\n";
    if (s.body.find("cube") != std::string::npos) g += R"(vec4 cube(vec4 q) {                       // cube map face selection: (t, s, 2 * major axis, face)
	vec3 d = vec3(q.z, q.w, q.x), a = abs(d);
	if (a.z >= a.x && a.z >= a.y) return vec4(-d.y, d.z < 0.0 ? -d.x : d.x, 2.0 * d.z, d.z < 0.0 ? 5.0 : 4.0);
	if (a.y >= a.x) return vec4(d.y < 0.0 ? -d.z : d.z, d.x, 2.0 * d.y, d.y < 0.0 ? 3.0 : 2.0);
	return vec4(-d.y, d.x < 0.0 ? d.z : -d.z, 2.0 * d.x, d.x < 0.0 ? 1.0 : 0.0);
}
vec3 cubeDir(vec3 p) {                      // and back to a direction for the sampler
	vec2 q = p.xy * 2.0 - 3.0; int f = int(p.z + 0.5);
	return f == 0 ? vec3(1.0, -q.y, -q.x) : f == 1 ? vec3(-1.0, -q.y, q.x) : f == 2 ? vec3(q.x, 1.0, q.y) : f == 3 ? vec3(q.x, -1.0, -q.y) : f == 4 ? vec3(q.x, -q.y, 1.0) : vec3(-q.x, -q.y, -1.0);
}
)";
    g += strf("\n#define c %sC\n#define b %sB\n\nvoid main() {\n", pre, pre);
    std::string t;
    for (int r : s.temps) t += strf("%sr%d = vec4(0.0)", t.empty() ? "" : ", ", r);
    if (!t.empty()) g += "\tvec4 " + t + ";\n";
    auto uses = [&](const char* w) { return s.body.find(w) != std::string::npos; };
    if (s.pixel) g += "\tvec4 oC0 = vec4(0.0);\n"; else g += "\tvec4 oPos = vec4(0.0, 0.0, 0.0, 1.0);\n";
    if (uses("oUnused")) g += "\tvec4 oUnused;\n";
    if (uses("ps")) g += "\tfloat ps = 0.0;\n";
    if (uses("pv")) g += "\tfloat pv = 0.0;\n";
    if (uses("texLod")) g += "\tfloat texLod = 0.0;\n";
    if (uses("p0")) g += "\tbool p0 = false, np0 = false;\n";
    if (uses("a0") || uses("aL")) g += "\tint a0 = 0, na0 = 0, aL = 0;\n";
    if (!s.pixel) for (auto& v : done) g += "\t" + v + " = vec4(0.0);\n";
    g += "\n" + s.body + "\n";
    if (s.pixel) {
        if (viewer) g += "\tif (oC0.w < uAlphaTest.x) discard;\n\toC0.rgb = mix(oC0.rgb * uExposure, uTint.rgb, uTint.a);\n";
        g += "\tfragColor = oC0;\n}\n";
    } else g += "\tgl_Position = vec4(oPos.xy, oPos.z * 2.0 - oPos.w, oPos.w);   // Direct3D depth range to OpenGL\n}\n";
    return g;
}
