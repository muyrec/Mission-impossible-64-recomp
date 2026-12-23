// MI64 Recomp - runs the game's audio microcode on the device by interpreting it, instead of using a
// C version recompiled from the ROM at build time. Copyright (C) 2026 Muyrec. GPL-3.0-or-later.
//
// The microcode itself is read from the game's memory (the game loads it from the player's ROM), so
// the app contains none of it. Each instruction does exactly what RSPRecomp's generated C does for it
// (see lib/N64ModernRuntime/N64Recomp/RSPRecomp/src/rsp_recomp.cpp), and the vector unit is the same
// implementation (librecomp/rsp_vu_impl.hpp), so the result is the same as the build-time version.
#include <cstdio>
#include <cstring>
#include <vector>
#include "recomp.h"
#include "librecomp/rsp.hpp"
#include "librecomp/rsp_vu_impl.hpp"

namespace {

// Calls F<e>() for a run-time element number 0-15.
#define MI64_E_CASE(n) case n: return f.template operator()<n>();
template<typename F> inline void with_element(uint32_t e, F&& f) {
    switch (e & 15) {
        MI64_E_CASE(0) MI64_E_CASE(1) MI64_E_CASE(2) MI64_E_CASE(3) MI64_E_CASE(4) MI64_E_CASE(5) MI64_E_CASE(6) MI64_E_CASE(7)
        MI64_E_CASE(8) MI64_E_CASE(9) MI64_E_CASE(10) MI64_E_CASE(11) MI64_E_CASE(12) MI64_E_CASE(13) MI64_E_CASE(14) MI64_E_CASE(15)
    }
}
#undef MI64_E_CASE

uint32_t imem[0x1000 / 4];

}

// Runs one microcode task. ucode_addr is the RDRAM address of the microcode's text (task->t.ucode),
// which rspboot would load at IMEM 0x080; DMEM already holds the ucode data and the OSTask.
RspExitReason mi64_rsp_interpret(uint8_t* rdram, uint32_t ucode_addr, uint32_t ucode_size) {
    // Load IMEM 0x080.. from RDRAM (word-swapped layout: a 32-bit read gives the big-endian word).
    memset(imem, 0, sizeof(imem));
    uint32_t text = ucode_addr & 0xFFFFF8;
    uint32_t words = std::min<uint32_t>(ucode_size ? ucode_size : 0xF80, 0xF80) / 4;
    for (uint32_t i = 0; i < words; i++) {
        imem[0x80 / 4 + i] = *(uint32_t*)(rdram + ((text + i * 4) & 0x7FFFFC));
    }

    uint32_t r[32] = {};
    r[1] = 0xFC0;
    uint32_t dma_mem_address = 0, dma_dram_address = 0;
    RSP rsp{};

    uint32_t pc = 0x080;               // IMEM offset of the instruction to run
    uint32_t next_pc = pc + 4;
    uint64_t steps = 0;
    for (;;) {
        if (++steps > 200000000ull) { fprintf(stderr, "audio microcode: runaway, stopped\n"); return RspExitReason::Unsupported; }
        uint32_t ins = imem[(pc & 0xFFC) / 4];
        uint32_t target = next_pc + 4; // where execution continues after this instruction
        bool branch = false; uint32_t branch_to = 0;

        uint32_t op = ins >> 26, rs = (ins >> 21) & 31, rt = (ins >> 16) & 31, rd = (ins >> 11) & 31, sa = (ins >> 6) & 31;
        uint32_t uimm = ins & 0xFFFF; int32_t simm = (int16_t)uimm;
        auto set = [&](uint32_t reg, uint32_t v) { if (reg) r[reg] = v; };
        auto take = [&](bool c, uint32_t to) { if (c) { branch = true; branch_to = to; } };
        uint32_t btarget = (next_pc + (simm << 2)) & 0xFFC;

        switch (op) {
        case 0x00: // SPECIAL
            switch (ins & 63) {
            case 0x00: set(rd, (uint32_t)((int32_t)r[rt] << sa)); break;
            case 0x02: set(rd, r[rt] >> sa); break;
            case 0x03: set(rd, (uint32_t)((int32_t)r[rt] >> sa)); break;
            case 0x04: set(rd, (uint32_t)((int32_t)r[rt] << (r[rs] & 31))); break;
            case 0x06: set(rd, r[rt] >> (r[rs] & 31)); break;
            case 0x07: set(rd, (uint32_t)((int32_t)r[rt] >> (r[rs] & 31))); break;
            case 0x08: take(true, r[rs] & 0xFFC); break;
            case 0x09: { uint32_t to = r[rs] & 0xFFC; set(rd, 0x1000 | ((next_pc + 4) & 0xFFF)); take(true, to); break; }
            case 0x0D: return RspExitReason::Broke;
            case 0x20: case 0x21: set(rd, r[rs] + r[rt]); break;
            case 0x22: case 0x23: set(rd, r[rs] - r[rt]); break;
            case 0x24: set(rd, r[rs] & r[rt]); break;
            case 0x25: set(rd, r[rs] | r[rt]); break;
            case 0x26: set(rd, r[rs] ^ r[rt]); break;
            case 0x27: set(rd, ~(r[rs] | r[rt])); break;
            case 0x2A: set(rd, (int32_t)r[rs] < (int32_t)r[rt] ? 1 : 0); break;
            case 0x2B: set(rd, r[rs] < r[rt] ? 1 : 0); break;
            default: goto unsupported;
            }
            break;
        case 0x01: // REGIMM
            switch (rt) {
            case 0x00: take((int32_t)r[rs] < 0, btarget); break;
            case 0x01: take((int32_t)r[rs] >= 0, btarget); break;
            case 0x10: { bool c = (int32_t)r[rs] < 0; r[31] = 0x1000 | ((next_pc + 4) & 0xFFF); take(c, btarget); break; }
            case 0x11: { bool c = (int32_t)r[rs] >= 0; r[31] = 0x1000 | ((next_pc + 4) & 0xFFF); take(c, btarget); break; }
            default: goto unsupported;
            }
            break;
        case 0x02: take(true, (ins << 2) & 0xFFC); break;
        case 0x03: r[31] = 0x1000 | ((next_pc + 4) & 0xFFF); take(true, (ins << 2) & 0xFFC); break;
        case 0x04: take(r[rs] == r[rt], btarget); break;
        case 0x05: take(r[rs] != r[rt], btarget); break;
        case 0x06: take((int32_t)r[rs] <= 0, btarget); break;
        case 0x07: take((int32_t)r[rs] > 0, btarget); break;
        case 0x08: case 0x09: set(rt, r[rs] + simm); break;
        case 0x0A: set(rt, (int32_t)r[rs] < simm ? 1 : 0); break;
        case 0x0B: set(rt, r[rs] < (uint32_t)simm ? 1 : 0); break;
        case 0x0C: set(rt, r[rs] & uimm); break;
        case 0x0D: set(rt, r[rs] | uimm); break;
        case 0x0E: set(rt, r[rs] ^ uimm); break;
        case 0x0F: set(rt, uimm << 16); break;
        case 0x10: // COP0
            if (rs == 0) {          // mfc0: no status flags set, DMAs finish at once, semaphore always free
                set(rt, 0);
            } else if (rs == 4) {   // mtc0
                switch (rd) {
                case 0: dma_mem_address = r[rt]; break;
                case 1: dma_dram_address = r[rt]; break;
                case 2: dma_rdram_to_dmem(rdram, dma_mem_address & 0xFFF, dma_dram_address, r[rt]); break;
                case 3: dma_dmem_to_rdram(rdram, dma_mem_address & 0xFFF, dma_dram_address, r[rt]); break;
                default: break;     // status, semaphore: ignored as in RSPRecomp
                }
            } else goto unsupported;
            break;
        case 0x12: // COP2
            if (ins & (1u << 25)) {
                uint32_t e = rs & 15, vt = rt, vs = rd, vd = sa;
                auto& V = rsp.vpu.r;
                switch (ins & 63) {
#define VOP(n, NAME) case n: with_element(e, [&]<int E>() { rsp.NAME<E>(V[vd], V[vs], V[vt]); }); break;
                VOP(0x00, VMULF) VOP(0x01, VMULU) VOP(0x03, VMULQ) VOP(0x04, VMUDL) VOP(0x05, VMUDM) VOP(0x06, VMUDN)
                VOP(0x07, VMUDH) VOP(0x08, VMACF) VOP(0x09, VMACU) VOP(0x0C, VMADL) VOP(0x0D, VMADM) VOP(0x0E, VMADN)
                VOP(0x0F, VMADH) VOP(0x10, VADD) VOP(0x11, VSUB) VOP(0x13, VABS) VOP(0x14, VADDC) VOP(0x15, VSUBC)
                VOP(0x20, VLT) VOP(0x21, VEQ) VOP(0x22, VNE) VOP(0x23, VGE) VOP(0x24, VCL) VOP(0x25, VCH) VOP(0x26, VCR)
                VOP(0x27, VMRG) VOP(0x28, VAND) VOP(0x29, VNAND) VOP(0x2A, VOR) VOP(0x2B, VNOR) VOP(0x2C, VXOR) VOP(0x2D, VNXOR)
#undef VOP
#define VDE(n, NAME) case n: with_element(e, [&]<int E>() { rsp.NAME<E>(V[vd], (u8)(vs & 7), V[vt]); }); break;
                VDE(0x30, VRCP) VDE(0x31, VRCPL) VDE(0x32, VRCPH) VDE(0x33, VMOV) VDE(0x34, VRSQ) VDE(0x35, VRSQL) VDE(0x36, VRSQH)
#undef VDE
                case 0x02: with_element(e, [&]<int E>() { rsp.VRNDP<E>(V[vd], (u8)vs, V[vt]); }); break;
                case 0x0A: with_element(e, [&]<int E>() { rsp.VRNDN<E>(V[vd], (u8)vs, V[vt]); }); break;
                case 0x0B: rsp.VMACQ(V[vd]); break;
                case 0x1D: with_element(e, [&]<int E>() { rsp.VSAR<E>(V[vd], V[vs]); }); break;
                case 0x37: case 0x3F: rsp.VNOP(); break;
                default: goto unsupported;
                }
            } else {
                uint32_t el = (ins >> 7) & 15;
                switch (rs) {
                case 0: { uint32_t v = r[rt]; with_element(el, [&]<int E>() { rsp.MFC2<E>(v, rsp.vpu.r[rd]); }); set(rt, v); break; }
                case 2: { uint32_t v = r[rt]; rsp.CFC2(v, (u8)rd); set(rt, v); break; }
                case 4: with_element(el, [&]<int E>() { rsp.MTC2<E>(r[rt], rsp.vpu.r[rd]); }); break;
                case 6: rsp.CTC2(r[rt], (u8)rd); break;
                default: goto unsupported;
                }
            }
            break;
        case 0x20: set(rt, (uint32_t)(int32_t)RSP_MEM_B(simm, r[rs])); break;
        case 0x21: set(rt, RSP_MEM_H_LOAD(simm, r[rs])); break;
        case 0x23: set(rt, RSP_MEM_W_LOAD(simm, r[rs])); break;
        case 0x24: set(rt, RSP_MEM_BU(simm, r[rs])); break;
        case 0x25: set(rt, RSP_MEM_HU_LOAD(simm, r[rs])); break;
        case 0x28: RSP_MEM_B(simm, r[rs]) = (int8_t)r[rt]; break;
        case 0x29: RSP_MEM_H_STORE(simm, r[rs], r[rt]); break;
        case 0x2B: RSP_MEM_W_STORE(simm, r[rs], r[rt]); break;
        case 0x32: case 0x3A: { // LWC2 / SWC2
            uint32_t el = (ins >> 7) & 15, vt = rt;
            s8 off = (s8)(((int8_t)((ins & 0x7F) << 1)) >> 1);
            uint32_t base = r[rs];
            auto& V = rsp.vpu.r;
            if (op == 0x32) {
                switch (rd) {
#define LOP(n, NAME) case n: with_element(el, [&]<int E>() { rsp.NAME<E>(V[vt], base, off); }); break;
                LOP(0, LBV) LOP(1, LSV) LOP(2, LLV) LOP(3, LDV) LOP(4, LQV) LOP(5, LRV) LOP(6, LPV) LOP(7, LUV) LOP(8, LHV) LOP(9, LFV)
#undef LOP
                case 11: with_element(el, [&]<int E>() { rsp.LTV<E>((u8)vt, base, off); }); break;
                default: goto unsupported;
                }
            } else {
                switch (rd) {
#define SOP(n, NAME) case n: with_element(el, [&]<int E>() { rsp.NAME<E>(V[vt], base, off); }); break;
                SOP(0, SBV) SOP(1, SSV) SOP(2, SLV) SOP(3, SDV) SOP(4, SQV) SOP(5, SRV) SOP(6, SPV) SOP(7, SUV) SOP(8, SHV) SOP(9, SFV) SOP(10, SWV)
#undef SOP
                case 11: with_element(el, [&]<int E>() { rsp.STV<E>((u8)vt, base, off); }); break;
                default: goto unsupported;
                }
            }
            break;
        }
        default:
            goto unsupported;
        }

        // Branches take effect after the delay slot.
        pc = next_pc;
        next_pc = branch ? branch_to : target;
        continue;
    unsupported:
        fprintf(stderr, "audio microcode: unsupported instruction %08x at %03x\n", ins, pc);
        return RspExitReason::Unsupported;
    }
}

// The audio task callback: interprets the microcode the game loaded (task->t.ucode).
RspExitReason mi64_audio_task(uint8_t* rdram, uint32_t ucode_addr) {
    const OSTask* task = (const OSTask*)&dmem[0xFC0];
    return mi64_rsp_interpret(rdram, ucode_addr, task->t.ucode_size);
}
