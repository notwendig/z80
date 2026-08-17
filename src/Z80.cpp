/* Copyright (regBC_[currp_].b[LSB]) 2014  Juergen Willi Sievers @notwendiger.
 * Includes all documented and possible undocumented opcodes.
 *
 *
 * This file is part of libZ80 - Zilog's Z80 instruction set emulator.
 *
 * libZ80 is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free
 * Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR regAF_[curaf_].b[MSB] PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 * If you got some questions or find  bugs or parts that could be made better
 * don't hesitate to drop a line by email: <notwendig@augenpunkte.de> or also
 * by Twitter @notwendiger
 *
 */

#include "Z80.h"


#include <unistd.h>
#include <assert.h>
#include <chrono>
#include <cmath>
#include <limits.h>
#include <assert.h>
#include <errno.h>
#include <limits>

#if !defined(Z80VERSION)
#error Z80VERSION not defined
#endif

const char* const Z80::version_ = Z80VERSION;
const char* const Z80::copyright_= "ZiLOG Z80 stuff © 1984-2024 by Jürgen Willi Sievers <JSievers@NadiSoft.de> is licensed under CC BY-NC-SA 4.0";

/*
 * Constructor
 */
Z80::Z80(cputype_t type)
:curaf_(0)
,currp_(0)
,regIX_{}
,regIY_{}
,regPC_{}
,regSP_{}
,regIR_{}
,regpM_(&regHL_[0])
,ccount_(0)
,instsec_(0)
,tackt_(0)
,tstates_(0)
,mhz_(0.0)
,target_mhz_(0.0)
,measurement_epoch_(0)
,pacing_epoch_(0)
,cputype_(type)
,IFF1_(0)
,IFF2_(0)
,IFFEI_(0)
,NMIF_(0)
,regIM_(IM0)
,busy_(false)
,displacement_(0)
,cpuid_(nullptr)
,mhzflg_(true)
,mhzid_(nullptr)
,terminated_(true)
{
    regAF_[0].w = regAF_[1].w = 0;
    regBC_[0].w = regBC_[1].w = 0;
    regDE_[0].w = regDE_[1].w = 0;
    regHL_[0].w = regHL_[1].w = 0;
    mhzid_ = new std::thread(&Z80::mhzthread, this);
}

/*
 * Destructor.
 */
Z80::~Z80()
{
    mhzflg_.store(false, std::memory_order_release);
    // Stop the cpu-thread if not done before.
    setPower(false);
    if (mhzid_ && mhzid_->joinable())
        mhzid_->join();
    delete mhzid_;
    mhzid_ = nullptr;
}

/**
 *	This function simulates the pins of the Z80
 *	It handles a bus structure that hands all pins to the environment and
 *	takes back the input signals. This function is a guard to prevent
 *	bus-direction misuse. It also handles RESET, BUSREQ and WAIT-States.
 */
uint16_t Z80::setBus(void)
{
    const bool nmiWasActive = (bus_.in_ & NMIREQ) != 0;
    uint16_t result;

    if (bus_.in_ & BUSREQ)
        bus_.out_ |= BUSACK;

    for (;;)
    {
        result = bus(bus_);

        const uint8_t input = bus_.in_;
        if ((input & (RESET | BUSREQ | WAIT)) == 0 &&
            (bus_.out_ & BUSACK) == 0)
            break;

        if (input & RESET)
            throw Z80EXCEPTION(Z80Exception::EXZ_RESET);

        if (input & BUSREQ)
        {
            bus_.out_ |= BUSACK;
            continue;
        }

        if (bus_.out_ & BUSACK)
        {
            bus_.out_ &= ~BUSACK;
            continue;
        }

        // WAIT is sampled again by the external bus callback. Clearing the
        // request here preserves the original one-wait-state behaviour.
        std::this_thread::yield();
        bus_.in_ &= ~WAIT;
    }

    if (!nmiWasActive && (bus_.in_ & NMIREQ))
        NMIF_ = 1;
    return result;
}

void Z80::busrequest(bool req)
{
    if(req)
    {
        if(isRunning())
        {
            if(std::this_thread::get_id()!= cpuid_->get_id())
            {
                bus_.in_ |= BUSREQ;
            }
            else
                throw( Z80EXCEPTION(Z80Exception::EXZ_RECURSIVE));
        }else
        {
            bus_.in_ |= BUSREQ;
            bus_.out_|= BUSACK;
        }
    }
    else
    {
        bus_.in_ &= ~BUSREQ;
        bus_.out_&= ~BUSACK;
    }
}


/**
 * \brief Reads one byte from the given address.
 *
 * Z80 read cycle takes 3 clock.
 * \ref WAIT
 * Reads one byte from the given address.
 *
 * @param addr	the address to read from.
 */
uint8_t Z80::rd(uint16_t addr)
{
    bus_.addr_ = addr;
    bus_.out_ ^= MEMREQ | RD;
    setBus();
    bus_.out_ ^= MEMREQ | RD;
    return bus_.data_;
}

/**
 * \brief Writes one byte to the given address.
 *
 * Z80 write cycle takes 3 clock.
 * \ref WAIT
 * writes one byte to the given address.
 *
 * @param addr	the address to write to
 * @param b	the byte to be written.
 */
void Z80::wr(uint16_t addr, uint8_t b)
{
    bus_.addr_ = addr;
    bus_.data_ = b;
    bus_.out_ ^= MEMREQ | WR;
    setBus();
    bus_.out_ ^= MEMREQ | WR;
}

/**
 * Set the bus to input request state and performs an input
 * bus cycle.
 * @param port the port 16bit
 * @return the byte read from port
 */
uint8_t Z80::io_in(uint16_t port)
{
    bus_.addr_ = port;		// set port on address bus
    bus_.out_ ^= IOREQ | RD;	// IO-Request and Read are active
    setBus();					// do bus cycle
    bus_.out_ ^= IOREQ | RD;	// reset control-bus
    return bus_.data_;		// return value from data-bus
}

/**
 * Set the bus to output request state and performs an output
 * bus cycle.
 */
void Z80::io_out(uint16_t port, uint8_t data)
{
    bus_.addr_ = port;		// set port on address bus
    bus_.data_ = data;
    bus_.out_ ^= IOREQ | WR;	// IO-Request and Write are active
    setBus();					// do bus cycle
    bus_.out_ ^= IOREQ | WR;	// reset control-bus
}
/*
 * Refresh cycle, after each M1 Cycle the Z80 performs this refresh
 */
void Z80::dorefresh(void)
{
    regIR_.b[LSB] = (regIR_.b[LSB] & 0x80)
                | ((regIR_.b[LSB]+1) & 0x7F);	// increment refresh counter (7bits only)

    bus_.addr_ = regIR_.w;				// address-bus is register regIR_.w LSB refresh-cnt.
    bus_.out_ ^= REFRESH | MEMREQ;	// Memory and Refresh-request are active.
    setBus();
    bus_.out_ ^= REFRESH | MEMREQ;	// Memory and Refresh-request are inactive.

}
/*
 * M1 instruction fetch cycle. Reads the first byte of each instruction
 */
uint8_t Z80::m1(uint16_t addr)
{
    bus_.addr_ = addr;
    bus_.out_ ^= M1 | RD | MEMREQ;// M1 and Memory and Read request are active
    setBus();						// do bus cycle
    bus_.out_ ^= M1 | RD | MEMREQ;// M1 and Memory and Read request are inactive
    dorefresh();					// after each M1 cycle a refresh will be performed.
    return 	bus_.data_;			// return data from M1 read cycle.
}
/*
 * Interrupt acknowledge cycle
 * like normal M1 but different control bus to
 * signal that an interrupt request was accepted now.
 */
uint8_t Z80::im1iack(uint16_t addr)
{
    bus_.addr_ = addr;
    bus_.out_ ^= M1 | RD | IOREQ;	// M1 and Ioreq and Read request are active
    setBus();						// do bus cycle
    bus_.out_ ^= M1 | RD | IOREQ;	// M1 and Ioreq and Read request are inactive
    dorefresh();					// after each M1ack cycle a refresh will be performed.
    return 	bus_.data_;			// return data from M1ack read cycle.
}

/*
 * Helper function reads one word (2byte)
 */
uint16_t Z80::nn(uint16_t pc)
{
    return rd(pc) | (rd(pc + 1) << 8);
}

/*
 * Helper function writes one word (2byte)
 */
void Z80::nn(uint16_t pc, uint16_t data)
{
    wr(pc, (uint8_t) data);
    wr(pc + 1, (uint8_t) (data >> 8));
}

void Z80::setf(flag_e f, bool to)
{
    if (to)
        setf(f);
    else
        clrf(f);
}
void Z80::setf(flag_e f)
{
    regAF_[curaf_].b[LSB] |= f;
}
void Z80::clrf(flag_e f)
{
    regAF_[curaf_].b[LSB] &= ~f;
}

uint8_t Z80::chkf(flag_e f) const
{
    return regAF_[curaf_].b[LSB] & f ? 1 : 0;
}

void Z80::invf(flag_e f)
{
    regAF_[curaf_].b[LSB] ^= f;
}

// parity lookup function
uint8_t Z80::parity(uint8_t of) const
{
    return (partab_[of>>3] & (0x80 >> (of & 0x07))) ? 0x04:0x00;
}

void Z80Bus::reset(void)
{
    // CPU BUS Setup
    in_ = 0;
    out_= 0;
    addr_ = 0;
    data_ = 0;
}

/*
 * Set the cpu to reset state
 */
void Z80::doreset(void)
{
    measurement_epoch_.fetch_add(1, std::memory_order_acq_rel);
    pacing_epoch_.fetch_add(1, std::memory_order_acq_rel);
    pacing_cv_.notify_all();
    ccount_.store(0, std::memory_order_relaxed); // Reset instruction counter
    tackt_.store(0, std::memory_order_relaxed);
    tstates_.store(0, std::memory_order_relaxed);
    instsec_.store(0, std::memory_order_relaxed);
    mhz_.store(0.0, std::memory_order_relaxed);

    regPC_.w = 0;			// cpu starts at 0x0000
    regIR_.w = 0;			// Reset Interrupt vector table and refresh counter
    IFF1_ = IFF2_ = 0;// Disable interrupt
    IFFEI_= 0;
    NMIF_= 0;
    regIM_   = IM0;			// Set interrupt mode 0

    bus_.reset();
    usleep(500);
}

/*
 * Flag check function
 * Check for a specific condition and return result to caller
 */
bool Z80::cc_NZ(void) const  { return !chkf(FLAG_Z); }	// none zero
bool Z80::cc_Z(void) const { return chkf(FLAG_Z);  }	// Zero
bool Z80::cc_NC(void) const { return !chkf(FLAG_C); }	// no carry
bool Z80::cc_C(void) const { return chkf(FLAG_C);  }	// carry
bool Z80::cc_PO(void) const { return !chkf(FLAG_P); }	// Parity odd / P-Flag??
bool Z80::cc_PE(void) const { return chkf(FLAG_P);  }	// Parity even/ P-Flag??
bool Z80::cc_P(void) const { return !chkf(FLAG_S); }	// Positive
bool Z80::cc_N(void) const { return chkf(FLAG_S);  }	// Negative
/*
 * Check-Function Dispatcher-Table to call test function by index.
 */
 const Z80::cc Z80::TableCC[8] = {
    &Z80::cc_NZ,
    &Z80::cc_Z,
    &Z80::cc_NC,
    &Z80::cc_C,
    &Z80::cc_PO,
    &Z80::cc_PE,
    &Z80::cc_P,
    &Z80::cc_N
};

bool Z80::testCondition(uint8_t conditionCode) const noexcept
{
    switch (conditionCode & 7) {
    case 0: return !chkf(FLAG_Z);
    case 1: return chkf(FLAG_Z);
    case 2: return !chkf(FLAG_C);
    case 3: return chkf(FLAG_C);
    case 4: return !chkf(FLAG_P);
    case 5: return chkf(FLAG_P);
    case 6: return !chkf(FLAG_S);
    default: return chkf(FLAG_S);
    }
}

/*
 * Arithmetic functions
 */
uint16_t Z80::alu_ADD(opc_t opc, uint16_t pc)
{
    // OPC: ADD r[z]; ADD n
    clrf(FLAG_C);
    return alu_ADC(opc, pc);
}

uint16_t Z80::alu_ADC(opc_t opc, uint16_t pc)
{
    // OPC: ADC r[z]; ADC n
    int tmp = opc.x == 2 ? r(opc.z, pc) : rd(pc++);
    int acu = regAF_[curaf_].b[MSB];
    int sum = acu + tmp + chkf(FLAG_C);
    int flg = acu ^ tmp ^ sum;
    regAF_[curaf_].b[MSB]= sum;
    regAF_[curaf_].b[LSB]= (sum & (FLAG_S | FLAG_Y | FLAG_X))
        | (((sum & 0xff) == 0) << SHIFT_Z)
        | (flg & FLAG_H)
        | (((flg >> 6) ^ (flg >> 5)) & FLAG_P)
        | ((flg >> 8) & FLAG_C);
    return pc;
}

uint16_t Z80::alu_SUB(opc_t opc, uint16_t pc)
{
    // OPC: SUB r[z]; SUB n
    clrf(FLAG_C);
    return alu_SBC(opc, pc);
}

uint16_t Z80::alu_SBC(opc_t opc, uint16_t pc)
{
    // OPC: SBC r[z]; SBC n
    int tmp = opc.x == 2 ? r(opc.z, pc) : rd(pc++);
    int acu = regAF_[curaf_].b[MSB];
    int sum = acu - tmp - chkf(FLAG_C);
    int flg = acu ^ tmp ^ sum;
    regAF_[curaf_].b[MSB]= sum;
    regAF_[curaf_].b[LSB]= (sum & (FLAG_S | FLAG_Y | FLAG_X))
        | (((sum & 0xff) == 0) << SHIFT_Z)
        | (flg & FLAG_H)
        | (((flg >> 6) ^ (flg >> 5)) & FLAG_P)
        | FLAG_N
        | ((flg >> 8) & FLAG_C);
    return pc;
}

uint16_t Z80::alu_AND(opc_t opc, uint16_t pc)
{
    // OPC: AND r[z];  AND n
    int sum = regAF_[curaf_].b[MSB]& (opc.x == 2 ? r(opc.z, pc) : rd(pc++));
    regAF_[curaf_].b[MSB]= sum;
    regAF_[curaf_].b[LSB]= (sum & (FLAG_S | FLAG_Y | FLAG_X))
        | ((sum == 0) << SHIFT_Z)
        | FLAG_H
        | parity(sum);
    return pc;
}

uint16_t Z80::alu_XOR(opc_t opc, uint16_t pc)
{
    // OPC: XOR r[z]; XOR n
    int sum = regAF_[curaf_].b[MSB] ^ (opc.x == 2 ? r(opc.z, pc): rd(pc++));
    regAF_[curaf_].b[MSB]= sum;
    regAF_[curaf_].b[LSB]= (sum & (FLAG_S | FLAG_Y | FLAG_X))
        | ((sum == 0) << SHIFT_Z)
        | parity(sum);

    return pc;
}

uint16_t Z80::alu_OR(opc_t opc, uint16_t pc)
{
    // OPC: OR r[z]; OR n
    int sum = regAF_[curaf_].b[MSB]| (opc.x == 2 ? r(opc.z, pc): rd(pc++));
    regAF_[curaf_].b[MSB]= sum;
    regAF_[curaf_].b[LSB]= (sum & (FLAG_S | FLAG_Y | FLAG_X))
        | ((sum == 0) << SHIFT_Z)
        | parity(sum);
    return pc;
}

uint16_t Z80::alu_CP(opc_t opc, uint16_t pc)
{
    // OPC: CP r[z]; CP n
    int tmp = opc.x == 2 ? r(opc.z, pc) : rd(pc++);
    regAF_[curaf_].b[LSB]= (regAF_[curaf_].b[LSB] & ~(FLAG_X | FLAG_Y))
        | (tmp & (FLAG_X | FLAG_Y));
    int acu = regAF_[curaf_].b[MSB];
    int sum = acu - tmp;
    int flg = acu ^ tmp ^ sum;
    regAF_[curaf_].b[LSB]= (sum & FLAG_S)
        | (((sum & 0xff) == 0) << SHIFT_Z)
        | (tmp & (FLAG_X | FLAG_Y))
        | (((flg >> 6) ^ (flg >> 5)) & FLAG_P)
        | FLAG_N
        | (flg & FLAG_H)
        | ((flg >> 8) & FLAG_C);
    return pc;
}
/*
 * Arithmetic-Function Dispatcher-Table to call arithmetic function by index.
 */
const Z80::decf Z80::Alutable[8] = {
    &Z80::alu_ADD,
    &Z80::alu_ADC,
    &Z80::alu_SUB,
    &Z80::alu_SBC,
    &Z80::alu_AND,
    &Z80::alu_XOR,
    &Z80::alu_OR,
    &Z80::alu_CP
};

/*
 * Rotate and shift functions
 */
uint16_t Z80::rot_RLC(opc_t opc, uint16_t pc)
{
    // OPC: RLC r[z]
    uint8_t n = r(opc.z, pc);
    int tmp = (n << 1) | (n >> 7);
    int flg = tmp & 1;
    regAF_[curaf_].b[LSB]= (tmp & (FLAG_S | FLAG_Y | FLAG_X))
        | (((tmp & 0xff) == 0) << SHIFT_Z)
        | parity(tmp)
        | !!flg;

    r(opc.z, tmp, pc);

    return pc;
}

uint16_t Z80::rot_RRC(opc_t opc, uint16_t pc)
{
    // OPC: RRC r[z]
    uint8_t n = r(opc.z, pc);
    int tmp = (n >> 1) | (n << 7);
    int flg = tmp & FLAG_S;
    regAF_[curaf_].b[LSB]= (tmp & (FLAG_S | FLAG_Y | FLAG_X))
        | (((tmp & 0xff) == 0) << SHIFT_Z)
        | parity(tmp)
        | !!flg;

    r(opc.z, tmp, pc);

    return pc;
}

uint16_t Z80::rot_RL(opc_t opc, uint16_t pc)
{
    // OPC: RL r[z]
    uint8_t n = r(opc.z, pc);
    int tmp = (n << 1) | chkf(FLAG_C);
    int flg = n & FLAG_S;
    regAF_[curaf_].b[LSB]= (tmp & (FLAG_S | FLAG_Y | FLAG_X))
        | (((tmp & 0xff) == 0) << SHIFT_Z)
        | parity(tmp)
        | !!flg;

    r(opc.z, tmp, pc);

    return pc;
}

uint16_t Z80::rot_RR(opc_t opc, uint16_t pc)
{
    // OPC: RR r[z]
    uint8_t n = r(opc.z, pc);
    int tmp = (n >> 1) | (chkf(FLAG_C) << 7);
    int flg = n & FLAG_C;
    regAF_[curaf_].b[LSB]= (tmp & (FLAG_S | FLAG_Y | FLAG_X))
        | (((tmp & 0xff) == 0) << SHIFT_Z)
        | parity(tmp)
        | !!flg;

    r(opc.z, tmp, pc);

    return pc;
}

uint16_t Z80::rot_SLA(opc_t opc, uint16_t pc)
{
    // OPC: SLA r[z]
    uint8_t n = r(opc.z, pc);
    int tmp = n << 1;
    int flg = n & FLAG_S;
    regAF_[curaf_].b[LSB]= (tmp & (FLAG_S | FLAG_Y | FLAG_X))
        | (((tmp & 0xff) == 0) << SHIFT_Z)
        | parity(tmp)
        | !!flg;

    r(opc.z, tmp, pc);

    return pc;
}

uint16_t Z80::rot_SRA(opc_t opc, uint16_t pc)
{
    // OPC: SRA r[z]
    uint8_t n = r(opc.z, pc);
    int tmp = (n >> 1) | (n & 0x80);
    int flg = n & FLAG_C;
    regAF_[curaf_].b[LSB]= (tmp & (FLAG_S | FLAG_Y | FLAG_X))
        | (((tmp & 0xff) == 0) << SHIFT_Z)
        | parity(tmp)
        | !!flg;

    r(opc.z, tmp, pc);

    return pc;
}

uint16_t Z80::rot_SLL(opc_t opc, uint16_t pc)
{
    // OPC: SLL r[z]
    uint8_t n = r(opc.z, pc);
    int tmp = (n << 1) | 1;
    int flg = n & FLAG_S;
    regAF_[curaf_].b[LSB]= (tmp & (FLAG_S | FLAG_Y | FLAG_X))
        | (((tmp & 0xff) == 0) << SHIFT_Z)
        | parity(tmp)
        | !!flg;

    r(opc.z, tmp, pc);

    return pc;
}

uint16_t Z80::rot_SRL(opc_t opc, uint16_t pc)
{
    // OPC: SRL r[z]
    uint8_t n = r(opc.z, pc);
    int tmp = n >> 1;
    int flg = n & FLAG_C;
    regAF_[curaf_].b[LSB]= (tmp & (FLAG_S | FLAG_Y | FLAG_X))
        | (((tmp & 0xff) == 0) << SHIFT_Z)
        | parity(tmp)
        | !!flg;

    r(opc.z, tmp, pc);

    return pc;
}

/*
 * Rotation and Shift-Function Dispatcher-Table
 * to call those functions by index.
 */
const Z80::decf Z80::Rottable[8] =
        {
        &Z80::rot_RLC,
        &Z80::rot_RRC,
        &Z80::rot_RL,
        &Z80::rot_RR,
        &Z80::rot_SLA,
        &Z80::rot_SRA,
        &Z80::rot_SLL,
        &Z80::rot_SRL
        };

/*
 * Single and Block/Auto Transfer and IO
 */
uint16_t Z80::blk_LDI(opc_t opc, uint16_t pc)
{    // OPC: LDI
    int acu = rd(regHL_[currp_].w++);
    wr(regDE_[currp_].w++, acu);
    acu += regAF_[curaf_].b[MSB];
    regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[LSB] & ~0x3e)
        | (acu & FLAG_X)
        | ((acu & 2) << SHIFT_H)
        | ((--regBC_[currp_].w != 0) << SHIFT_P);
    return pc;
}
uint16_t Z80::blk_LDIR(opc_t opc, uint16_t pc)
{    // OPC: LDIR
    blk_LDI(opc,pc);
    condition_=chkf(FLAG_P);
    return condition_ ? pc - 2 : pc;
}

uint16_t Z80::blk_CPI(opc_t opc, uint16_t pc)
{    // OPC: CPI
    int acu = regAF_[curaf_].b[MSB];
    int tmp = rd(regHL_[currp_].w++);
    int sum = acu - tmp;
    int flg = acu ^ tmp ^ sum;
    regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[LSB] & FLAG_C)
        | (sum & FLAG_S)
        | (!(sum & 0xff) << SHIFT_Z)
        | (((sum - ((flg & 0x10)>>4))&2) << 4) // SHIFT_Y
        | (flg & FLAG_H)
        | ((sum - ((flg >> 0x04) & 1)) & FLAG_X)
        | (--regBC_[currp_].w != 0) << SHIFT_P
        | FLAG_N;

    if ((sum & 0x0F) == 0x08 && (flg & FLAG_H) != 0)
        regAF_[curaf_].b[LSB] &= ~8;
    return pc;
}
uint16_t Z80::blk_CPIR(opc_t opc, uint16_t pc)
{    // OPC: CPIR
    blk_CPI(opc, pc);
    condition_=!chkf(FLAG_Z) && chkf(FLAG_P);
    return  condition_? pc -2: pc;
}

uint16_t Z80::blk_INI(opc_t opc, uint16_t pc)
{    // OPC: INI
    wr(regHL_[currp_].w++, io_in(regBC_[currp_].w));
    setf(FLAG_N);
    setf(FLAG_Z, !--regBC_[currp_].b[MSB]);
    return pc;
}
uint16_t Z80::blk_INIR(opc_t opc, uint16_t pc)
{    // OPC: INIR
    blk_INI(opc, pc);
    condition_=!chkf(FLAG_Z);
    return condition_ ? pc -2:pc;
}

uint16_t Z80::blk_OUTI(opc_t opc, uint16_t pc)
{    // OPC: OUTI
    io_out(regBC_[currp_].w,rd(regHL_[currp_].w++));
    setf(FLAG_N);
    setf(FLAG_Z, !--regBC_[currp_].b[MSB]);
    return pc;
}
uint16_t Z80::blk_OUTIR(opc_t opc, uint16_t pc)
{    // OUTIR
    blk_OUTI(opc, pc);
    condition_=!chkf(FLAG_Z);
    return condition_ ? pc -2:pc;
}

uint16_t Z80::blk_LDD(opc_t opc, uint16_t pc)
{    // OPC: LDD
    int acu = rd(regHL_[currp_].w--);
    wr(regDE_[currp_].w--, acu);
    acu += regAF_[curaf_].b[MSB];
    regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[LSB] & (FLAG_C|FLAG_Z|FLAG_S))
        | (acu & FLAG_X)
        | ((acu & 2) << 4) // FLAG_Y
        | ((--regBC_[currp_].w != 0) << SHIFT_P);

    return pc;
}
uint16_t Z80::blk_LDDR(opc_t opc, uint16_t pc)
{    // LDDR
    blk_LDD(opc,pc);
    condition_=chkf(FLAG_P);
    return condition_ ? pc - 2 : pc;
}

uint16_t Z80::blk_CPD(opc_t opc, uint16_t pc)
{    // OPC: CPD
    int acu = regAF_[curaf_].b[MSB];
    int tmp = rd(regHL_[currp_].w--);
    int sum = acu - tmp;
    int flg = acu ^ tmp ^ sum;
    regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[LSB] & FLAG_C)
        | (sum & FLAG_S)
        | (!(sum & 0xff) << SHIFT_Z)
        | (((sum - ((flg&16)>>4))&2) << 4) // FLAG_Y
        | (flg & FLAG_H)
        | ((sum - ((flg >> 4) & 1)) & FLAG_X)
        | (--regBC_[currp_].w != 0) << SHIFT_P
        | FLAG_N;

    if ((sum & 15) == 8 && (flg & 16) != 0)
    regAF_[curaf_].b[LSB] &= ~8;
    return pc;
}
uint16_t Z80::blk_CPDR(opc_t opc, uint16_t pc)
{    //	CPDR
    blk_CPD(opc, pc);
    condition_=!chkf(FLAG_Z) && chkf(FLAG_P);
    return  condition_? pc -2: pc;
}

uint16_t Z80::blk_IND(opc_t opc, uint16_t pc)
{    // OPC: IND
    wr(regHL_[currp_].w--, io_in(regBC_[currp_].w));
    setf(FLAG_N);
    setf(FLAG_Z, --regBC_[currp_].b[MSB]==0);
    return pc;
}
uint16_t Z80::blk_INDR(opc_t opc, uint16_t pc)
{    // OPC: INDR
    blk_IND(opc, pc);
    condition_=!chkf(FLAG_Z);
    return condition_ ? pc -2:pc;
}

uint16_t Z80::blk_OUTD(opc_t opc, uint16_t pc)
{    // OPC: OUTD
    io_out(regBC_[currp_].w,rd(regHL_[currp_].w--));
    setf(FLAG_N);
    setf(FLAG_Z, --regBC_[currp_].b[MSB]==0);
    return pc;
}
uint16_t Z80::blk_OUTDR(opc_t opc, uint16_t pc)
{    // OUTDR
    blk_OUTD(opc, pc);
    condition_=!chkf(FLAG_Z);
    return condition_ ? pc -2:pc;
}

uint64_t Z80::instsec() const noexcept
{
    return instsec_.load(std::memory_order_relaxed);
}

double Z80::mhz() const noexcept
{
    return mhz_.load(std::memory_order_relaxed);
}

bool Z80::setMHz(double requestedMHz) noexcept
{
    constexpr double minimumLimitedMHz = 0.000001; // one T-state/second
    if (!std::isfinite(requestedMHz) || requestedMHz < 0.0 ||
        (requestedMHz > 0.0 && requestedMHz < minimumLimitedMHz))
        return false;

    target_mhz_.store(requestedMHz, std::memory_order_release);
    pacing_epoch_.fetch_add(1, std::memory_order_acq_rel);
    pacing_cv_.notify_all();
    return true;
}

const Z80::decf Z80::BlkTable[4][4] = {
    {
        // LDI	CPI		INI		OUTI
        &Z80::blk_LDI,
        &Z80::blk_CPI,
        &Z80::blk_INI,
        &Z80::blk_OUTI
    },
    {
        // LDD	CPD		IND		OUTD
        &Z80::blk_LDD,
        &Z80::blk_CPD,
        &Z80::blk_IND,
        &Z80::blk_OUTD
    },
    {
        // LDIR	CPIR	INIR	OTIR
        &Z80::blk_LDIR,
        &Z80::blk_CPIR,
        &Z80::blk_INIR,
        &Z80::blk_OUTIR
    },
    {
        // LDDR	CPDR	INDR	OTDR
        &Z80::blk_LDDR,
        &Z80::blk_CPDR,
        &Z80::blk_INDR,
        &Z80::blk_OUTDR
    }
};

uint16_t Z80::BaseEDX1Z(opc_t opc, uint16_t pc)
{
    switch (opc.z)
    {
    case 0:
        if (opc.y == 6)    // OPC: IN (regBC_[currp_].b[LSB])
        {
            regAF_[curaf_].b[MSB]= io_in(regBC_[currp_].w);
            regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[LSB] & FLAG_C)
                | (regAF_[curaf_].b[MSB] & (FLAG_S | FLAG_Y | FLAG_X))
                | (((regAF_[curaf_].b[MSB] & 0xff) == 0) << SHIFT_Z)
                | parity(regAF_[curaf_].b[MSB]);
        }
        else
        {		// OPC: IN r[y], (regBC_[currp_].b[LSB])
            int tmp = io_in(regBC_[currp_].w);
            r(opc.y,tmp, pc);
            regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[LSB] & FLAG_C)
                | (tmp & (FLAG_S | FLAG_Y | FLAG_X))
                | (((tmp & 0xff) == 0) << SHIFT_Z)
                |parity(tmp);
        }
        break;
    case 1:
        if(opc.y == 6)    // OPC: OUT (regBC_[currp_].b[LSB])
        {
            io_out(regBC_[currp_].w,0);
        }
        else
        {		// OPC: OUT (regBC_[currp_].b[LSB]), r[y]
            io_out(regBC_[currp_].w,r(opc.y, pc));
        }
        break;
    case 2:
        if(opc.q)    // OPC: ADC regHL_[currp_].w, rp[p]
        {
            uint16_t &r = rp(opc.p);
            int sum = regHL_[currp_].w + r + chkf(FLAG_C);
            int flg = (regHL_[currp_].w ^ r ^ sum) >> 8;
            regHL_[currp_].w = sum;
            regAF_[curaf_].b[LSB] = ((sum >> 8) & (FLAG_S | FLAG_Y | FLAG_X))
                | (((sum & 0xffff) == 0) << SHIFT_Z)
                | (((flg >> 6) ^ (flg >> 5)) & 4)
                | (flg & 0x10)
                | ((flg >> 8) & 1);
        }
        else
        {    // OPC: SBC regHL_[currp_].w, rp[p]

            uint16_t& r = rp(opc.p);
            int sum = regHL_[currp_].w - r - chkf(FLAG_C);
            int flg = (regHL_[currp_].w ^ r ^ sum) >> 8;
            regHL_[currp_].w = sum;
            regAF_[curaf_].b[LSB] = ((sum >> 8) & (FLAG_S | FLAG_Y | FLAG_X))
                | (((sum & 0xffff) == 0) << SHIFT_Z)
                | (((flg >> 6) ^ (flg >> 5)) & 4)
                | (flg & 0x10)
                | FLAG_N
                | ((flg >> 8) & 1);
        }
        break;
    case 3:
        if(!opc.q)    // OPC: LD (nn), rp[p]
        {
            nn(nn(pc),rp(opc.p));
        }
        else
        {    // OPC: LD rp[p], (nn)
            rp(opc.p) = nn(nn(pc));
        }
        pc += 2;
        break;

    case 4:			// OPC: NEG
        {
            int tmp = regAF_[curaf_].b[MSB];
            regAF_[curaf_].b[MSB] = 0-regAF_[curaf_].b[MSB];
            regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[MSB] & (FLAG_S | FLAG_Y | FLAG_X))
                | ((regAF_[curaf_].b[MSB] == 0) << SHIFT_Z)
                | (((tmp & 0x0f) != 0) << SHIFT_H)
                | ((tmp == 0x80) << SHIFT_P)
                | FLAG_N
                | (tmp != 0);
        }
        break;
    case 5:
        if( 1 != opc.y ) // RETN
        {
            IFF1_ = IFF2_;
            //IFF2_ = 0;
        }
        //  RETI
        pc = nn(regSP_.w);
        regSP_.w +=2;
        break;
    case 6:// OPC: IM im[y]
        {
            static const int_mode_t im[] = {
                IM0,IM0,IM1,IM2,IM0,IM0,IM1,IM2
            };
            regIM_ = im[opc.y];
        }
        break;
    case 7:
        switch(opc.y)
        {
            case 0:	// OPC: LD I, A
                regIR_.b[MSB] = regAF_[curaf_].b[MSB];
                break;
            case 1:	// OPC: LD R, A
                regIR_.b[LSB] = regAF_[curaf_].b[MSB];
                break;
            case 2:	// OPC: LD A, I
                regAF_[curaf_].b[MSB] = regIR_.b[MSB];
                regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[LSB] & 0x29)
                    | (regIR_.b[MSB] & 0x80)
                    | ((regIR_.b[MSB] == 0) << SHIFT_Z)
                    | (IFF2_ << 2);
                break;
            case 3:	// OPC: LD A, R
                regAF_[curaf_].b[MSB] = regIR_.b[LSB];
                regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[LSB] & 0x29)
                    | (regIR_.b[LSB] & 0x80)
                    | ((regIR_.b[LSB] == 0) << SHIFT_Z)
                    | (IFF2_ << 2);
                break;

            case 4:// OPC: RRD
                {
                int tmp = rd(regHL_[currp_].w);
                int acu = regAF_[curaf_].b[MSB];
                wr(regHL_[currp_].w, ((tmp>>4)&0xF) | (acu << SHIFT_H));
                acu = (acu & 0xf0) | (tmp & 0x0F);
                regAF_[curaf_].b[MSB] = acu;
                regAF_[curaf_].b[LSB] = (acu & (FLAG_S | FLAG_Y | FLAG_X))
                    | (((acu & 0xff) == 0) << SHIFT_Z)
                    | parity(acu)
                    | (regAF_[curaf_].b[LSB] & 1);
                }
            break;
            case 5:		// OPC: RLD
                {
                int tmp = rd(regHL_[currp_].w);
                int acu = regAF_[curaf_].b[MSB];
                wr(regHL_[currp_].w, (tmp << SHIFT_H) | (acu & 0x0F));
                acu = (acu & 0xf0) | ((tmp >> 4)&0xF);
                regAF_[curaf_].b[MSB] = acu;
                regAF_[curaf_].b[LSB] = (acu & (FLAG_S | FLAG_Y | FLAG_X))
                    | (((acu & 0xff) == 0) << 6)
                    | parity(acu)
                    | (regAF_[curaf_].b[LSB] & 1);

                }
                break;
            case 6:	// OPC:	NONI
            case 7:	// OPC: NONI
                pc = noni(opc, pc);
            break;
        }
        break;
    }
    return pc++;
}

uint16_t & Z80::rp(int n)
{
    assert( n <= 3);

    switch (n)
    {
        case 0:
            return regBC_[currp_].w;
        case 1:
            return regDE_[currp_].w;
        case 2:
            return regpM_->w;
    }
    return regSP_.w;
}

uint16_t & Z80::rp2(int n)
{
    assert( n <= 3);

    return n == 3 ? regAF_[curaf_].w : rp(n);
}

uint8_t& Z80::r(uint8_t n, uint16_t &pc)
{
    assert( n <= 7);
    switch(n)
    {
        case 0:return regBC_[currp_].b[MSB];
        case 1:return regBC_[currp_].b[LSB];
        case 2:return regDE_[currp_].b[MSB];
        case 3:return regDE_[currp_].b[LSB];
        case 4:return regpM_->b[MSB];
        case 5:return regpM_->b[LSB];
        case 7:return regAF_[curaf_].b[MSB];
    }
    static uint8_t tmp;
    uint16_t adr = regpM_->w;
    if(regpM_ != &regHL_[currp_])
    {
        adr += (pc - regPC_.w) > 1 ? displacement_ : displacement_ = dis(pc++);
    }
    tmp = rd(adr);
    return tmp;
}

void Z80::r(uint8_t n, uint8_t d, uint16_t &pc)
{
    assert( n <= 7);
    if (n == 6)
    {
        uint16_t adr = regpM_->w;
        if(regpM_ != &regHL_[currp_])
            adr += (pc - regPC_.w) > 1 ? displacement_ : displacement_ = dis(pc++);
        wr(adr,d);
    }
    else r(n, pc) = d;
}


uint16_t Z80::DecodeCB(uint16_t pc)
{
    if(regpM_ != &regHL_[currp_])
        displacement_ = dis(pc++);

    opc_t opc = m1(pc++);

    switch (opc.x) {
    case 0: return DecodeBaseCBX0(opc, pc);
    case 1: return DecodeBaseCBX1(opc, pc);
    case 2: return DecodeBaseCBX2(opc, pc);
    default: return DecodeBaseCBX3(opc, pc);
    }
}

uint16_t Z80::DecodeED(uint16_t pc)
{
    opc_t opc = m1(pc++);
    switch (opc.x)
    {
        case 1:
            pc = BaseEDX1Z(opc, pc);
            break;
        case 2:
            if (opc.z <= 3 && opc.y >= 4) {
                switch ((opc.y & 3) * 4 + opc.z) {
                case 0: pc = blk_LDI(opc, pc); break;
                case 1: pc = blk_CPI(opc, pc); break;
                case 2: pc = blk_INI(opc, pc); break;
                case 3: pc = blk_OUTI(opc, pc); break;
                case 4: pc = blk_LDD(opc, pc); break;
                case 5: pc = blk_CPD(opc, pc); break;
                case 6: pc = blk_IND(opc, pc); break;
                case 7: pc = blk_OUTD(opc, pc); break;
                case 8: pc = blk_LDIR(opc, pc); break;
                case 9: pc = blk_CPIR(opc, pc); break;
                case 10: pc = blk_INIR(opc, pc); break;
                case 11: pc = blk_OUTIR(opc, pc); break;
                case 12: pc = blk_LDDR(opc, pc); break;
                case 13: pc = blk_CPDR(opc, pc); break;
                case 14: pc = blk_INDR(opc, pc); break;
                default: pc = blk_OUTDR(opc, pc); break;
                }
            }
            break;
        case 0:
        case 3:
        default:
            pc = noni(opc, pc);
            break;
    }
    return pc;
}

uint16_t Z80::Decode(uint16_t pc)
{
    regPC_.w = pc;
    return Decode();
}

uint16_t Z80::Decode(void)
{
    regpM_ = &regHL_[currp_];
    uint16_t pc,PC;
    pc = PC = regPC_.w;
    opc_t opc;
    condition_=false;
    const uint16_t timingPair = instructionTStatesPair(PC);

    if(IFFEI_) // last instruction was EI
    {
        IFFEI_ = 0;
        opc = m1(pc);
    }
    else if (NMIF_ || (bus_[INTREQ] && IFF1_))
    {
        if(bus_[HALT])
        {
            bus_.out_ ^= HALT;
            pc++;
        }

        // None maskable interrupt
        if (NMIF_)
        {
            IFF2_ = IFF1_;
            IFF1_ = NMIF_ = 0;
            regSP_.w -= 2;
            nn(regSP_.w, pc);
            pc = 0x66;
            opc = im1iack(pc);
        }
        else // Maskable Interrupt
        {

            IFF1_ = IFF2_ = 0;
            switch (regIM_)
            {
                case IM0:	// Hardware provides next command
                    opc = im1iack(0);
                    pc--;
                    break;
                case IM1:	// CALL to 0x0038
                    regSP_.w -= 2;
                    nn(regSP_.w, pc);
                    regPC_.w = pc = 0x38;
                    opc = im1iack(pc);
                    break;
                case IM2:	// Vector interrupt
                    regSP_.w -= 2;
                    nn(regSP_.w, pc);
                    regPC_.w = pc = nn((regIR_.w & 0xFF00) | (im1iack(pc) & ~1));
                    opc = m1(pc);
                    break;
            }
        }
    }
    else
        opc = m1(pc);
    do
    {
        busy_ = false;
        switch (opc.x) {
        case 0: pc = DecodeBaseX0(opc, pc + 1); break;
        case 1: pc = DecodeBaseX1(opc, pc + 1); break;
        case 2: pc = DecodeBaseX2(opc, pc + 1); break;
        default: pc = DecodeBaseX3(opc, pc + 1); break;
        }
        regPC_.w = pc;
        if(!busy_)	break;
        opc = m1(pc);
    }while(1);

    const uint8_t completedTStates = condition_
        ? static_cast<uint8_t>(timingPair >> 8)
        : static_cast<uint8_t>(timingPair);
    tstates_.store(completedTStates, std::memory_order_relaxed);

    // Decode()/step() and cputhread() are mutually exclusive writers. Using
    // relaxed load/store avoids the locked read-modify-write instructions
    // generated by fetch_add while keeping readers race-free.
    tackt_.store(tackt_.load(std::memory_order_relaxed) + completedTStates,
                 std::memory_order_relaxed);
    ccount_.store(ccount_.load(std::memory_order_relaxed) + 1,
                  std::memory_order_relaxed);
    return regPC_.w ;
}

uint16_t Z80::DecodeBaseX0(opc_t opc, uint16_t pc)
{
    switch (opc.z) {
    case 0: return DecodeBaseX0Z0(opc, pc);
    case 1: return DecodeBaseX0Z1(opc, pc);
    case 2: return DecodeBaseX0Z2(opc, pc);
    case 3: return DecodeBaseX0Z3(opc, pc);
    case 4: return DecodeBaseX0Z4(opc, pc);
    case 5: return DecodeBaseX0Z5(opc, pc);
    case 6: return DecodeBaseX0Z6(opc, pc);
    default: return DecodeBaseX0Z7(opc, pc);
    }
}

uint16_t Z80::DecodeBaseX1(opc_t opc, uint16_t pc)
{
    if (opc.y == 6 && opc.z == 6)    // OPC: HALT
    {
        bus_.out_ |= HALT;
        pc--;
    }
    else				// LD r[y], r[z]
    {
        reg_t *rtmp = regpM_;
        uint8_t tmp;

        if( regpM_ != &regHL_[currp_] && opc.z >= 4 && opc.z <= 5 && opc.y == 6)
        {
            regpM_ = &regHL_[currp_];
            tmp = r(opc.z, pc);
            regpM_ = rtmp;
        }else if( regpM_ != &regHL_[currp_] && opc.y >= 4 && opc.y <= 5 && opc.z == 6)
        {
            tmp = r(opc.z, pc);
            regpM_ = &regHL_[currp_];
        }
        else
            tmp = r(opc.z, pc);
        r(opc.y, tmp, pc);
    }
    return pc;
}

uint16_t Z80::DecodeBaseX2(opc_t opc, uint16_t pc)
{
    // OPC: alu[y] r[z]
    switch (opc.y) {
    case 0: return alu_ADD(opc, pc);
    case 1: return alu_ADC(opc, pc);
    case 2: return alu_SUB(opc, pc);
    case 3: return alu_SBC(opc, pc);
    case 4: return alu_AND(opc, pc);
    case 5: return alu_XOR(opc, pc);
    case 6: return alu_OR(opc, pc);
    default: return alu_CP(opc, pc);
    }
}

uint16_t Z80::DecodeBaseX3(opc_t opc, uint16_t pc)
{
    switch (opc.z) {
    case 0: return DecodeBaseX3Z0(opc, pc);
    case 1: return DecodeBaseX3Z1(opc, pc);
    case 2: return DecodeBaseX3Z2(opc, pc);
    case 3: return DecodeBaseX3Z3(opc, pc);
    case 4: return DecodeBaseX3Z4(opc, pc);
    case 5: return DecodeBaseX3Z5(opc, pc);
    case 6: return DecodeBaseX3Z6(opc, pc);
    default: return DecodeBaseX3Z7(opc, pc);
    }
}

const Z80::decf Z80::BaseX[4] =
        {
        &Z80::DecodeBaseX0, &Z80::DecodeBaseX1,
        &Z80::DecodeBaseX2, &Z80::DecodeBaseX3
        };

uint16_t Z80::DecodeBaseX0Z0(opc_t opc, uint16_t pc)
{
    switch (opc.y)
    {
        case 0:			//      OPC: NOP
            // NOP
            break;
        case 1:			// OPC: EX regAF_[curaf_].w, regAF_[curaf_].w'
            curaf_ = 1 - curaf_;
            break;
        case 2:			// OPC: DJNZ d
            if (--regBC_[currp_].b[MSB])
            {
                condition_=true;
                pc = (int16_t)pc + dis(pc) + 1;
            }
            else
            pc++;
            break;
            case 3:			// OPC: JR d
                pc = (int16_t)pc + dis(pc) + 1;
            break;
            case 4: // OPC: JR cc[y-4], d
            case 5:
            case 6:
            case 7:
                if ((condition_=testCondition(opc.y - 4)))
                {
                    pc = (int16_t)pc + dis(pc) + 1;
                }
                else
                pc++;
                break;
        }
        return pc;
    }

uint16_t Z80::DecodeBaseX0Z1(opc_t opc, uint16_t pc)
{
    if (opc.q)
    {
        // OPC: ADD regHL_[currp_].w, rp[p]
        uint16_t & t = rp(2);
        int sum = t + rp(opc.p);
        int flg = (t ^ rp(opc.p) ^ sum) >> 8;
        t = sum;
        regAF_[curaf_].b[LSB]= (regAF_[curaf_].b[LSB] & ~0x3b) | ((sum >> 8) & 0x28) |
        (flg & 0x10) | ((flg >> 8) & 1);
    }
    else
    {
        // OPC: LD rp[p], nn
        rp (opc.p) = nn (pc);
        pc += 2;
    }
    return pc;
}

uint16_t Z80::DecodeBaseX0Z2(opc_t opc, uint16_t pc)
{
    switch (opc.p)
    {
        case 0:
            if (opc.q)		// OPC: LD regAF_[curaf_].b[MSB], (regBC_[currp_].w)
            {
                regAF_[curaf_].b[MSB]= rd (regBC_[currp_].w);
            }
            else			// OPC: LD (regBC_[currp_].w), regAF_[curaf_].b[MSB]
            {
                wr (regBC_[currp_].w, regAF_[curaf_].b[MSB]);
            }
            break;
            case 1:
            if (opc.q)		// OPC: LD regAF_[curaf_].b[MSB], (regDE_[currp_].w)
            {
                regAF_[curaf_].b[MSB] = rd (regDE_[currp_].w);
            }
            else			// OPC: LD (regDE_[currp_].w), regAF_[curaf_].b[MSB]
            {
                wr (regDE_[currp_].w, regAF_[curaf_].b[MSB]);
            }
            break;
            case 2:
            if (opc.q)		// OPC: LD regHL_[currp_].w, (nn)
            {
                rp (2) = nn(nn (pc));
            }
            else			// OPC: LD (nn), regHL_[currp_].w
            {
                nn (nn(pc),rp(2));
            }
            pc += 2;
            break;
            case 3:
            if (opc.q)		// OPC: LD regAF_[curaf_].b[MSB], (nn)
            {
                regAF_[curaf_].b[MSB] = rd (nn (pc));
            }
            else			// OPC: LD (nn), regAF_[curaf_].b[MSB]
            {
                wr (nn (pc), regAF_[curaf_].b[MSB]);
            }
            pc += 2;
            break;
        }
        return pc;
    }

uint16_t Z80::DecodeBaseX0Z3(opc_t opc, uint16_t pc)
{
    if (opc.q)			// OPC: DEC rp[p]
    {
        rp(opc.p)--;
        }
    else				// OPC: INC rp[p]
    {
        rp(opc.p)++;

        }
    return pc;
}

uint16_t Z80::DecodeBaseX0Z4(opc_t opc, uint16_t pc)
{
    // OPC: INC r[y]

    int tmp = r(opc.y, pc) + 1;
    regAF_[curaf_].b[LSB]= (regAF_[curaf_].b[LSB] & ~0xfe)
                    | (tmp & (FLAG_S | FLAG_Y | FLAG_X))
                    | (((tmp & 0xff) == 0) << SHIFT_Z)
                    | (((tmp & 0xf) == 0) << SHIFT_H)
                    | ((tmp == 0x80) << SHIFT_P);
    r(opc.y, tmp, pc);
    return pc;
}

uint16_t Z80::DecodeBaseX0Z5(opc_t opc, uint16_t pc)
{
    // OPC: DEC r[y]
    int tmp = r(opc.y, pc) - 1;
    regAF_[curaf_].b[LSB]= (regAF_[curaf_].b[LSB] & ~0xfe)
                            | (tmp & (FLAG_S | FLAG_Y | FLAG_X))
                            | (((tmp & 0xff) == 0) << SHIFT_Z)
                            | (((tmp & 0xf) == 0xf) << SHIFT_H)
                            | ((tmp == 0x7f) << SHIFT_P)
                            | 2;
    r(opc.y, tmp, pc);
    return pc;
}

uint16_t Z80::DecodeBaseX0Z6(opc_t opc, uint16_t pc)
{
    // OPC: LD r[y], n
    r(opc.y, pc);
    r(opc.y, rd(pc++), pc);
    return pc;
}

uint16_t Z80::DecodeBaseX0Z7(opc_t opc, uint16_t pc)
{
    switch (opc.y)
    {
        case 0:			//      RLCA
            regAF_[curaf_].w= ((regAF_[curaf_].w >> 7) & 0x0128)
                                | ((regAF_[curaf_].w << 1) & ~0x1ff)
                                | (regAF_[curaf_].w & 0xc4)
                                | ((regAF_[curaf_].w >> 15) & 1);
            break;
            case 1:			//      RRCA
            {
                int tmp = regAF_[curaf_].b[MSB];
                int sum = tmp >> 1;
                regAF_[curaf_].w = ((tmp & 1) << 15)
                                | (sum << 8)
                                | (sum & 0x28)
                                | (regAF_[curaf_].w & 0xc4)
                                | (tmp & 1);
            }
            break;
            case 2:			//       RLA
            regAF_[curaf_].w = ((regAF_[curaf_].w << 8) & 0x0100)
                            | ((regAF_[curaf_].w >> 7) & 0x28)
                            | ((regAF_[curaf_].w << 1) & ~0x01ff)
                            | (regAF_[curaf_].w & 0xc4)
                            | ((regAF_[curaf_].w >> 15) & 1);
            break;
            case 3://       RRA
            {
                int tmp = regAF_[curaf_].b[MSB];
                int sum = tmp >> 1;
                regAF_[curaf_].w = ((regAF_[curaf_].w & 1) << 15)
                                | (sum << 8)
                                | (sum & 0x28)
                                | (regAF_[curaf_].w & 0xc4)
                                | (tmp & 1);
            }break;
            case 4:			//       DAA
            {
                int acu = regAF_[curaf_].b[MSB];
                int tmp = 0xF & acu;
                int flg = chkf(FLAG_C);
                if (chkf(FLAG_N))
                { /* last operation was a subtract */
                    int hd = flg || (acu > 0x99);
                    if (chkf(FLAG_H) || (tmp > 9))
                    { /* adjust low digit */
                        if (tmp > 5)
                        clrf(FLAG_H);
                        acu -= 6;
                        acu &= 0xff;
                    }
                    if (hd) /* adjust high digit */
                    acu -= 0x160;
                }
                else
                { /* last operation was an add */
                    if (chkf(FLAG_H) || (tmp > 9))
                    { /* adjust low digit */

                        if (tmp > 9)
                        setf(FLAG_H);
                        else
                        clrf(FLAG_H);
                        acu += 6;
                    }
                    if (flg || ((acu & 0x1f0) > 0x90)) /* adjust high digit */
                    acu += 0x60;
                }
                flg |= (acu >> 8) & 1;
                acu &= 0xff;
                regAF_[curaf_].b[MSB] = acu;
                regAF_[curaf_].b[LSB] = (acu & (FLAG_S | FLAG_Y | FLAG_X))
                                | ((acu == 0) << SHIFT_Z)
                                | (regAF_[curaf_].b[LSB] & 0x12)
                                | parity(acu)
                                | flg;
            }
            break;
            case 5:			//      CPL
            regAF_[curaf_].b[MSB] = ~regAF_[curaf_].b[MSB];
            regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[LSB] & 0xc5)
                            | (regAF_[curaf_].b[MSB] & 0x28)
                            | 0x12;
            break;
            case 6://       SCF
            regAF_[curaf_].w = (regAF_[curaf_].w & ~0x3b)
                            | ((regAF_[curaf_].w >> 8) & 0x28)
                            | 1;
            break;
            case 7://       CCF
            regAF_[curaf_].w = (regAF_[curaf_].w & ~0x3b)
                            | ((regAF_[curaf_].w >> 8) & 0x28)
                            | ((regAF_[curaf_].w & 1) << SHIFT_H)
                            | (~regAF_[curaf_].w & 1);
            break;
        }
        return pc;
    }

const Z80::decf Z80::BaseX0Z[8] =
        {
        &Z80::DecodeBaseX0Z0, &Z80::DecodeBaseX0Z1,
        &Z80::DecodeBaseX0Z2, &Z80::DecodeBaseX0Z3,
        &Z80::DecodeBaseX0Z4, &Z80::DecodeBaseX0Z5,
        &Z80::DecodeBaseX0Z6, &Z80::DecodeBaseX0Z7
        };

uint16_t Z80::DecodeBaseX3Z0(opc_t opc, uint16_t pc)
{    // OPC: RET cc[y]
    if ((condition_=testCondition(opc.y)))
    {
        pc = nn(regSP_.w);
        regSP_.w += 2;
    }
    return pc;
}

uint16_t Z80::DecodeBaseX3Z1(opc_t opc, uint16_t pc)
{
    if (!opc.q)
    {				// OPC: POP rp2[p]
        rp2(opc.p) = nn(regSP_.w);
        regSP_.w += 2;
    }
    else
    {
        switch (opc.p)
        {
            case 0:		// OPC: RET
                pc = nn(regSP_.w);
                regSP_.w += 2;
                break;
            case 1:		// OPC: EXX
                currp_ = 1 - currp_;
                break;
            case 2:		// OPC: JP regHL_[currp_].w
                pc = rp(2);
                break;
            case 3:		// OPC: LD regSP_.w, regHL_[currp_].w
                regSP_.w = rp(2);
                break;
        }
    }
    return pc;
}

uint16_t Z80::DecodeBaseX3Z2(opc_t opc, uint16_t pc)
{    // OPC: JP cc[y], nn
    if ((condition_=testCondition(opc.y)))
    {
        pc = nn(pc);
    }
    else
        pc += 2;
    return pc;
}

uint16_t Z80::DecodeBaseX3Z3(opc_t opc, uint16_t pc)
{
    switch (opc.y)
    {
        case 0:			// OPC: JP nn
i8080jmp:
            pc = nn(pc);
            break;
        case 1:			// OPC: (CB prefix)
            if(Intel8080 == isType())
                goto i8080jmp;
            pc = DecodeCB(pc);
            break;
        case 2:			// OPC: OUT (n), regAF_[curaf_].b[MSB]
            io_out((regAF_[curaf_].w& 0xFF00) | rd(pc++), regAF_[curaf_].b[MSB]);
            break;
            case 3:			// OPC: IN regAF_[curaf_].b[MSB], (n)
            regAF_[curaf_].b[MSB] = io_in ((regAF_[curaf_].w &0xFF00) | rd(pc++));
            break;
            case 4:// OPC: EX (regSP_.w), regHL_[currp_].w
            {
                int tmp = nn(regSP_.w);
                nn(regSP_.w, rp(2));
                rp (2) = tmp;
            }break;
            case 5:			// OPC: EX regDE_[currp_].w, regHL_[currp_].w
            {
                int tmp = regDE_[currp_].w;
                regDE_[currp_].w = regHL_[currp_].w;
                regHL_[currp_].w = tmp;
            }break;
            case 6:			// OPC: DI
            IFF1_ = IFF2_ = 0;
            break;
            case 7:// OPC: EI
                IFF1_ = IFF2_ = IFFEI_ = 1;
            break;
        }
        return pc;
    }

uint16_t Z80::DecodeBaseX3Z4(opc_t opc, uint16_t pc)
{	// OPC: CALL cc[y], nn
    if ((condition_=testCondition(opc.y)))
    {
        regSP_.w -= 2;
        nn(regSP_.w, pc + 2);
        pc = nn(pc);
    }
    else
        pc += 2;
    return pc;
}

uint16_t Z80::DecodeBaseX3Z5(opc_t opc, uint16_t pc)
{
    if (!opc.q)			// OPC: PUSH rp2[p]
    {
        regSP_.w -= 2;
        nn(regSP_.w, rp2(opc.p));
    }
    else
    {
        switch (opc.p)
        {
            case 0:		// OPC: CALL nn
i8080call:
                regSP_.w -= 2;
                nn(regSP_.w, pc + 2);
                pc = nn(pc);
                break;
            case 1:		// OPC: (DD prefix)
                if(Intel8080 == isType())
                    goto i8080call;
                regpM_ = &regIX_;
                busy_ = true;
                //pc = DecodeDD(pc);
                break;
            case 2:		// OPC: (ED prefix)
                if(Intel8080 == isType())
                    goto i8080call;
                regpM_ = &regHL_[currp_];
                pc = DecodeED(pc);
                break;
            case 3:		// OPC: (FD prefix)
                if(Intel8080 == isType())
                    goto i8080call;
                regpM_ = &regIY_;
                busy_ = true;
                //pc = DecodeFD(pc);
                break;
        }
    }
    return pc;
}

uint16_t Z80::DecodeBaseX3Z6(opc_t opc, uint16_t pc)
{
    // POC: alu[y] n
    return (this->*Alutable[opc.y])(opc, pc);
}

uint16_t Z80::DecodeBaseX3Z7(opc_t opc, uint16_t pc)
{
    // OPC: RST y*8
    regSP_.w -= 2;
    nn(regSP_.w, pc);
    pc = opc.y << 3;
    return pc;
}

const Z80::decf Z80::BaseX3Z[8] =
        {
        &Z80::DecodeBaseX3Z0, &Z80::DecodeBaseX3Z1,
        &Z80::DecodeBaseX3Z2, &Z80::DecodeBaseX3Z3,
        &Z80::DecodeBaseX3Z4, &Z80::DecodeBaseX3Z5,
        &Z80::DecodeBaseX3Z6, &Z80::DecodeBaseX3Z7 };

uint16_t Z80::DecodeBaseCBX0(opc_t opc, uint16_t pc)
{    // OPC: rot[y] r[z]

    // rx = (i?+d) if ix/iy selected;
    if (regpM_ != &regHL_[currp_] && opc.z != 6)
            r(opc.z, r(6, pc), pc);
    uint16_t res;
    switch (opc.y) {
    case 0: res = rot_RLC(opc, pc); break;
    case 1: res = rot_RRC(opc, pc); break;
    case 2: res = rot_RL(opc, pc); break;
    case 3: res = rot_RR(opc, pc); break;
    case 4: res = rot_SLA(opc, pc); break;
    case 5: res = rot_SRA(opc, pc); break;
    case 6: res = rot_SLL(opc, pc); break;
    default: res = rot_SRL(opc, pc); break;
    }
    if (regpM_ != &regHL_[currp_] && opc.z != 6)
            r(6, r(opc.z, pc), pc);
    return res;
}

uint16_t Z80::DecodeBaseCBX1(opc_t opc, uint16_t pc)
{    // OPC: BIT y, r[z]
    int tmp;
    if(regpM_ != &regHL_[currp_])
        tmp = r(6, pc);
    else
    {
        tmp = r(opc.z, pc);
    }

    if (tmp & (1 << opc.y))
        regAF_[curaf_].b[LSB]= (regAF_[curaf_].b[LSB] & ~0xfe)
                        | 0x10
                        | ((opc.y == 7) << 7);
    else
        regAF_[curaf_].b[LSB] = (regAF_[curaf_].b[LSB] & ~0xfe) | 0x54;

    if (opc.z != 6)
        regAF_[curaf_].b[LSB]|= (tmp & 0x28);

    return pc;
}

uint16_t Z80::DecodeBaseCBX2(opc_t opc, uint16_t pc)
{    // OPC: 	RES y, r[z]
    int tmp;
    if(regpM_ != &regHL_[currp_])
        tmp = r(6, pc);
    else
        tmp = r(opc.z, pc);

    tmp &= ~(1 << opc.y);

    r(opc.z, tmp, pc);

    if (regpM_ != &regHL_[currp_] && opc.z != 6)
        r(6, tmp, pc);
    return pc;
}

uint16_t Z80::DecodeBaseCBX3(opc_t opc, uint16_t pc)
{    // OPC: SET y, r[z]
    int tmp;
    if(regpM_ != &regHL_[currp_])
        tmp = r(6, pc);
    else
        tmp = r(opc.z, pc);

    tmp |= (1 << opc.y);

    r(opc.z, tmp, pc);

    if (regpM_ != &regHL_[currp_] && opc.z != 6)
        r(6, tmp, pc);
    return pc;
}

const Z80::decf Z80::BaseCBX[4] = {
    &Z80::DecodeBaseCBX0,
    &Z80::DecodeBaseCBX1,
    &Z80::DecodeBaseCBX2,
    &Z80::DecodeBaseCBX3
};


uint16_t Z80::step(uint16_t pc)
{
    regPC_.w = pc;
    return step();
}

// Do one instruction on current program counter.
uint16_t Z80::step(void)
{
    if(isRunning())
        throw((Z80Exception::EXZ_RECURSIVE));
    uint16_t res = Decode();
    return res;
}

uint8_t Z80::T_States() const noexcept
{
    return tstates_.load(std::memory_order_relaxed);
}

void Z80::cputhread()
{
    using pacing_clock = std::chrono::steady_clock;
    constexpr auto minimumSleep = std::chrono::microseconds(200);

    terminated_.store(false, std::memory_order_release);
    doreset();

    auto pacingStart = pacing_clock::now();
    uint64_t pacingStartTicks = tackt_.load(std::memory_order_relaxed);
    uint64_t activePacingEpoch = pacing_epoch_.load(std::memory_order_acquire);

    do{
        if(bus_[BUSREQ])
        {
            do{
                bus_.out_|=BUSACK;
                usleep(5);
            } while (bus_[BUSREQ]&&!terminated_.load(std::memory_order_acquire));
            bus_.out_&=~BUSACK;

            pacingStart = pacing_clock::now();
            pacingStartTicks = tackt_.load(std::memory_order_relaxed);
            activePacingEpoch = pacing_epoch_.load(std::memory_order_acquire);
        }
        else
        {
            try{
				//cout << *this << endl;
                Decode();
            } catch (Z80Exception &ex)
            {
                cerr << "cputhread: " << ex.what() << endl;
                if(Z80Exception::EXZ_RESET != ex.exid())
                    throw;
                cerr << "+ + + RESET + + +" << endl;
                doreset();
            }

            const double limitMHz = target_mhz_.load(std::memory_order_acquire);

            // Unlimited mode is the performance-critical path. Do not call
            // steady_clock::now() or load the pacing counters after every
            // instruction when no limit is configured.
			#if 1
            if (limitMHz > 0.0) {
                const uint64_t epoch =
                    pacing_epoch_.load(std::memory_order_acquire);
                const uint64_t ticks =
                    tackt_.load(std::memory_order_relaxed);

                if (epoch != activePacingEpoch || ticks < pacingStartTicks) {
                    pacingStart = pacing_clock::now();
                    pacingStartTicks = ticks;
                    activePacingEpoch = epoch;
                }

                const double targetSeconds =
                    static_cast<double>(ticks - pacingStartTicks) /
                    (limitMHz * 1'000'000.0);
                const auto deadline = pacingStart +
                    std::chrono::duration_cast<pacing_clock::duration>(
                        std::chrono::duration<double>(targetSeconds));
                const auto now = pacing_clock::now();

                // Run in short bursts instead of sleeping after every opcode.
                if (deadline - now >= minimumSleep) {
                    std::unique_lock<std::mutex> lock(pacing_mutex_);
                    pacing_cv_.wait_until(lock, deadline, [this, activePacingEpoch] {
                        return terminated_.load(std::memory_order_acquire) ||
                               pacing_epoch_.load(std::memory_order_acquire) !=
                                   activePacingEpoch;
                    });
                }
            }
			#endif
        }
    }while (!terminated_.load(std::memory_order_acquire));
}

void Z80::mhzthread()
{
    using clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;

    auto previousTime = clock::now();
    uint64_t previousTicks = tackt_.load(std::memory_order_relaxed);
    uint64_t previousInstructions = ccount_.load(std::memory_order_relaxed);
    uint64_t previousEpoch = measurement_epoch_.load(std::memory_order_acquire);

    while (mhzflg_.load(std::memory_order_acquire))
    {
        std::this_thread::sleep_for(100ms);

        const auto now = clock::now();
        const uint64_t ticks = tackt_.load(std::memory_order_relaxed);
        const uint64_t instructions = ccount_.load(std::memory_order_relaxed);
        const uint64_t epoch = measurement_epoch_.load(std::memory_order_acquire);
        const double elapsedSeconds =
            std::chrono::duration<double>(now - previousTime).count();
        const bool running = !terminated_.load(std::memory_order_acquire);

        if (!running || epoch != previousEpoch ||
            ticks < previousTicks || instructions < previousInstructions ||
            elapsedSeconds <= 0.0)
        {
            mhz_.store(0.0, std::memory_order_relaxed);
            instsec_.store(0, std::memory_order_relaxed);
        }
        else
        {
            const uint64_t elapsedTicks = ticks - previousTicks;
            const uint64_t elapsedInstructions = instructions - previousInstructions;

            mhz_.store(
                static_cast<double>(elapsedTicks) / elapsedSeconds / 1'000'000.0,
                std::memory_order_relaxed);
            instsec_.store(
                static_cast<uint64_t>(
                    static_cast<double>(elapsedInstructions) / elapsedSeconds + 0.5),
                std::memory_order_relaxed);
        }

        previousTime = now;
        previousTicks = ticks;
        previousInstructions = instructions;
        previousEpoch = epoch;
    }

    mhz_.store(0.0, std::memory_order_relaxed);
    instsec_.store(0, std::memory_order_relaxed);
}
bool Z80::setPower(bool to)
{
    if (!to) {
        if (cpuid_ == nullptr) {
            return false;
        }

        terminated_.store(true, std::memory_order_release);
        pacing_cv_.notify_all();

        if (cpuid_->joinable()) {
            cpuid_->join();
        }

        delete cpuid_;
        cpuid_ = nullptr;

        mhz_.store(0.0, std::memory_order_relaxed);
        instsec_.store(0, std::memory_order_relaxed);

        return true;
    }

    if (cpuid_ != nullptr) {
        return false;
    }

    terminated_.store(false, std::memory_order_release);
    doreset();

    cpuid_ = new std::thread(&Z80::cputhread, this);

    return true;
}

uint8_t Z80::tstates(uint16_t pc)
{
    return instructionTStates(pc, condition_);
}

uint8_t Z80::instructionTStates(uint16_t pc, bool condition) const
{
    const uint16_t pair = instructionTStatesPair(pc);
    return condition ? static_cast<uint8_t>(pair >> 8)
                     : static_cast<uint8_t>(pair);
}

uint16_t Z80::instructionTStatesPair(uint16_t pc) const
{
    const auto pack = [](uint8_t normal, uint8_t alternate) noexcept {
        return static_cast<uint16_t>(normal) |
               (static_cast<uint16_t>(alternate) << 8);
    };

    uint8_t opcode = rmem(pc++);

    if (cputype_ == Intel8080)
        return pack(tackttbl_[0][opcode][2], tackttbl_[0][opcode][3]);

    unsigned indexPrefixCount = 0;
    while (opcode == 0xDD || opcode == 0xFD) {
        ++indexPrefixCount;
        opcode = rmem(pc++);
    }

    if (indexPrefixCount != 0) {
        if (opcode == 0xCB) {
            ++pc; // skip IX/IY displacement
            const uint8_t cbOpcode = rmem(pc);
            const uint8_t cycles = ((cbOpcode >> 6) == 1) ? 20 : 23;
            const uint8_t total = static_cast<uint8_t>(
                cycles + 4 * (indexPrefixCount - 1));
            return pack(total, total);
        }

        if (opcode == 0xED) {
            const uint8_t edOpcode = rmem(pc);
            const uint8_t prefixCycles =
                static_cast<uint8_t>(4 * indexPrefixCount);
            return pack(
                static_cast<uint8_t>(tackttbl_[3][edOpcode][0] + prefixCycles),
                static_cast<uint8_t>(tackttbl_[3][edOpcode][1] + prefixCycles));
        }

        const uint8_t normalIndexed = tackttbl_[2][opcode][0];
        const uint8_t alternateIndexed = tackttbl_[2][opcode][1];

        if (normalIndexed == 4 && alternateIndexed == 4) {
            const uint8_t prefixCycles =
                static_cast<uint8_t>(4 * indexPrefixCount);
            return pack(
                static_cast<uint8_t>(tackttbl_[0][opcode][0] + prefixCycles),
                static_cast<uint8_t>(tackttbl_[0][opcode][1] + prefixCycles));
        }

        const uint8_t repeatedPrefixCycles =
            static_cast<uint8_t>(4 * (indexPrefixCount - 1));
        return pack(
            static_cast<uint8_t>(normalIndexed + repeatedPrefixCycles),
            static_cast<uint8_t>(alternateIndexed + repeatedPrefixCycles));
    }

    switch (opcode) {
    case 0xCB: {
        const uint8_t cbOpcode = rmem(pc);
        return pack(tackttbl_[1][cbOpcode][0], tackttbl_[1][cbOpcode][1]);
    }
    case 0xED: {
        const uint8_t edOpcode = rmem(pc);
        return pack(tackttbl_[3][edOpcode][0], tackttbl_[3][edOpcode][1]);
    }
    default:
        return pack(tackttbl_[0][opcode][0], tackttbl_[0][opcode][1]);
    }
}

const uint8_t Z80::partab_[32] = {
        0x96, 0x69,	0x69, 0x96,	0x69, 0x96,	0x96, 0x69,
        0x69, 0x96,	0x96, 0x69,	0x96, 0x69,	0x69, 0x96,
        0x69, 0x96,	0x96, 0x69,	0x96, 0x69,	0x69, 0x96,
        0x96, 0x69,	0x69, 0x96,	0x69, 0x96,	0x96, 0x69
};

const uint8_t Z80::tackttbl_[4][256][4]={
    {
        {   4,  4,  4,  4},/* 00 	 nop */
        {  10, 10, 10, 10},/* 01 	 ld bc,%s */
        {   7,  7,  7,  7},/* 02 	 ld (bc),a */
        {   6,  6,  5,  5},/* 03 	 inc bc */
        {   4,  4,  5,  5},/* 04 	 inc b */
        {   4,  4,  5,  5},/* 05 	 dec b */
        {   7,  7,  7,  7},/* 06 	 ld b,%s */
        {   4,  4,  4,  4},/* 07 	 rlca */
        {   4,  4,  4,  4},/* 08 	 ex af,af' */
        {  11, 11, 10, 10},/* 09 	 add hl,bc */
        {   7,  7,  7,  7},/* 0a 	 ld a,(bc) */
        {   6,  6,  5,  5},/* 0b 	 dec bc */
        {   4,  4,  5,  5},/* 0c 	 inc c */
        {   4,  4,  5,  5},/* 0d 	 dec c */
        {   7,  7,  7,  7},/* 0e 	 ld c,%s */
        {   4,  4,  4,  4},/* 0f 	 rrca */
        {   8, 13,  4,  4},/* 10 	 djnz %s */
        {  10, 10, 10, 10},/* 11 	 ld de,%s */
        {   7,  7,  7,  7},/* 12 	 ld (de),a */
        {   6,  6,  5,  5},/* 13 	 inc de */
        {   4,  4,  5,  5},/* 14 	 inc d */
        {   4,  4,  5,  5},/*15 	 dec d */
        {   7,  7,  7,  7},/* 16 	 ld d,%s */
        {   4,  4,  4,  4},/* 17 	 rla */
        {  12, 12,  4,  4},/* 18 	 jr %s */
        {  11, 11, 10, 10},/* 19 	 add hl,de */
        {   7,  7,  7,  7},/* 1a 	 ld a,(de) */
        {   6,  6,  5,  5},/* 1b 	 dec de */
        {   4,  4,  5,  5},/* 1c 	 inc e */
        {   4,  4,  5,  5},/* 1d 	 dec e */
        {   7,  7,  7,  7},/* 1e 	 ld e,%s */
        {   4,  4,  4,  4},/* 1f 	 rra */
        {   7, 12,  4,  4},/* 20 	 jr nz,%s */
        {  10, 10, 10, 10},/* 21 	 ld hl,%s */
        {  16, 16, 16, 16},/* 22 	 ld (%s),hl */
        {   6,  6,  5,  5},/* 23 	 inc hl */
        {   4,  4,  5,  5},/* 24 	 inc h */
        {   4,  4,  5,  5},/* 25 	 dec h */
        {   7,  7,  7,  7},/* 26 	 ld h,%s */
        {   4,  4,  4,  4},/* 27 	 daa */
        {   7, 12,  4,  4},/* 28 	 jr z,%s */
        {  11, 11, 10, 10},/* 29 	 add hl,hl */
        {  16, 16, 16, 16},/* 2a 	 ld hl,(%s) */
        {   6,  6,  5,  5},/* 2b 	 dec hl */
        {   4,  4,  5,  5},/* 2c 	 inc l */
        {   4,  4,  5,  5},/* 2d 	 dec l */
        {   7,  7,  7,  7},/* 2e 	 ld l,%s */
        {   4,  4,  4,  4},/* 2f 	 cpl */
        {   7, 12,  4,  4},/* 30 	 jr nc,%s */
        {  10, 10, 10, 10},/* 31 	 ld sp,%s */
        {  13, 13, 13, 13},/* 32 	 ld (%s),a */
        {   6,  6,  5,  5},/* 33 	 inc sp */
        {  11, 11, 10, 10},/* 34 	 inc (hl) */
        {  11, 11, 10, 10},/* 35 	 dec (hl) */
        {  10, 10, 10, 10},/* 36 	 ld (hl),%s */
        {   4,  4,  4,  4},/* 37 	 scf */
        {   7, 12,  4,  4},/* 38 	 jr c,%s */
        {  11, 11, 10, 10},/* 39 	 add hl,sp */
        {  13, 13, 13, 13},/* 3a 	 ld a,(%s) */
        {   6,  6,  5,  5},/* 3b 	 dec sp */
        {   4,  4,  5,  5},/* 3c 	 inc a */
        {   4,  4,  5,  5},/* 3d 	 dec a */
        {   7,  7,  7,  7},/* 3e 	 ld a,%s */
        {   4,  4,  4,  4},/* 3f 	 ccf */
        {   4,  4,  5,  5},/* 40 	 ld b,b */
        {   4,  4,  5,  5},/* 41 	 ld b,c */
        {   4,  4,  5,  5},/* 42 	 ld b,d */
        {   4,  4,  5,  5},/* 43 	 ld b,e */
        {   4,  4,  5,  5},/* 44 	 ld b,h */
        {   4,  4,  5,  5},/* 45 	 ld b,l */
        {   7,  7,  7,  7},/* 46 	 ld b,(hl) */
        {   4,  4,  5,  5},/* 47 	 ld b,a */
        {   4,  4,  5,  5},/* 48 	 ld c,b */
        {   4,  4,  5,  5},/* 49 	 ld c,c */
        {   4,  4,  5,  5},/* 4a 	 ld c,d */
        {   4,  4,  5,  5},/* 4b 	 ld c,e */
        {   4,  4,  5,  5},/* 4c 	 ld c,h */
        {   4,  4,  5,  5},/* 4d 	 ld c,l */
        {   7,  7,  7,  7},/* 4e 	 ld c,(hl) */
        {   4,  4,  5,  5},/* 4f 	 ld c,a */
        {   4,  4,  5,  5},/* 50 	 ld d,b */
        {   4,  4,  5,  5},/* 51 	 ld d,c */
        {   4,  4,  5,  5},/* 52 	 ld d,d */
        {   4,  4,  5,  5},/* 53 	 ld d,e */
        {   4,  4,  5,  5},/* 54 	 ld d,h */
        {   4,  4,  5,  5},/* 55 	 ld d,l */
        {   7,  7,  7,  7},/* 56 	 ld d,(hl) */
        {   4,  4,  5,  5},/* 57 	 ld d,a */
        {   4,  4,  5,  5},/* 58 	 ld e,b */
        {   4,  4,  5,  5},/* 59 	 ld e,c */
        {   4,  4,  5,  5},/* 5a 	 ld e,d */
        {   4,  4,  5,  5},/* 5b 	 ld e,e */
        {   4,  4,  5,  5},/* 5c 	 ld e,h */
        {   4,  4,  5,  5},/* 5d 	 ld e,l */
        {   7,  7,  7,  7},/* 5e 	 ld e,(hl) */
        {   4,  4,  5,  5},/* 5f 	 ld e,a */
        {   4,  4,  5,  5},/* 60 	 ld h,b */
        {   4,  4,  5,  5},/* 61 	 ld h,c */
        {   4,  4,  5,  5},/* 62 	 ld h,d */
        {   4,  4,  5,  5},/* 63 	 ld h,e */
        {   4,  4,  5,  5},/* 64 	 ld h,h */
        {   4,  4,  5,  5},/* 65 	 ld h,l */
        {   7,  7,  7,  7},/* 66 	 ld h,(hl) */
        {   4,  4,  5,  5},/* 67 	 ld h,a */
        {   4,  4,  5,  5},/* 68 	 ld l,b */
        {   4,  4,  5,  5},/* 69 	 ld l,c */
        {   4,  4,  5,  5},/* 6a 	 ld l,d */
        {   4,  4,  5,  5},/* 6b 	 ld l,e */
        {   4,  4,  5,  5},/* 6c 	 ld l,h */
        {   4,  4,  5,  5},/* 6d 	 ld l,l */
        {   7,  7,  7,  7},/* 6e 	 ld l,(hl) */
        {   4,  4,  5,  5},/* 6f 	 ld l,a */
        {   7,  7,  7,  7},/* 70 	 ld (hl),b */
        {   7,  7,  7,  7},/* 71 	 ld (hl),c */
        {   7,  7,  7,  7},/* 72 	 ld (hl),d */
        {   7,  7,  7,  7},/* 73 	 ld (hl),e */
        {   7,  7,  7,  7},/* 74 	 ld (hl),h */
        {   7,  7,  7,  7},/* 75 	 ld (hl),l */
        {   4,  4,  7,  7},/* 76 	 halt */
        {   7,  7,  7,  7},/* 77 	 ld (hl),a */
        {   4,  4,  5,  5},/* 78 	 ld a,b */
        {   4,  4,  5,  5},/* 79 	 ld a,c */
        {   4,  4,  5,  5},/* 7a 	 ld a,d */
        {   4,  4,  5,  5},/* 7b 	 ld a,e */
        {   4,  4,  5,  5},/* 7c 	 ld a,h */
        {   4,  4,  5,  5},/* 7d 	 ld a,l */
        {   7,  7,  7,  7},/* 7e 	 ld a,(hl) */
        {   4,  4,  5,  5},/* 7f 	 ld a,a */
        {   4,  4,  4,  4},/* 80 	 add a,b */
        {   4,  4,  4,  4},/* 81 	 add a,c */
        {   4,  4,  4,  4},/* 82 	 add a,d */
        {   4,  4,  4,  4},/* 83 	 add a,e */
        {   4,  4,  4,  4},/* 84 	 add a,h */
        {   4,  4,  4,  4},/* 85 	 add a,l */
        {   7,  7,  7,  7},/* 86 	 add a,(hl) */
        {   4,  4,  4,  4},/* 87 	 add a,a */
        {   4,  4,  4,  4},/* 88 	 adc a,b */
        {   4,  4,  4,  4},/* 89 	 adc a,c */
        {   4,  4,  4,  4},/* 8a 	 adc a,d */
        {   4,  4,  4,  4},/* 8b 	 adc a,e */
        {   4,  4,  4,  4},/* 8c 	 adc a,h */
        {   4,  4,  4,  4},/* 8d 	 adc a,l */
        {   7,  7,  7,  7},/* 8e 	 adc a,(hl) */
        {   4,  4,  4,  4},/* 8f 	 adc a,a */
        {   4,  4,  4,  4},/* 90 	 sub b */
        {   4,  4,  4,  4},/* 91 	 sub c */
        {   4,  4,  4,  4},/* 92 	 sub d */
        {   4,  4,  4,  4},/* 93 	 sub e */
        {   4,  4,  4,  4},/* 94 	 sub h */
        {   4,  4,  4,  4},/* 95 	 sub l */
        {   7,  7,  7,  7},/* 96 	 sub (hl) */
        {   4,  4,  4,  4},/* 97 	 sub a */
        {   4,  4,  4,  4},/* 98 	 sbc a,b */
        {   4,  4,  4,  4},/* 99 	 sbc a,c */
        {   4,  4,  4,  4},/* 9a 	 sbc a,d */
        {   4,  4,  4,  4},/* 9b 	 sbc a,e */
        {   4,  4,  4,  4},/* 9c 	 sbc a,h */
        {   4,  4,  4,  4},/* 9d 	 sbc a,l */
        {   7,  7,  7,  7},/* 9e 	 sbc a,(hl) */
        {   4,  4,  4,  4},/* 9f 	 sbc a,a */
        {   4,  4,  4,  4},/* a0 	 and b */
        {   4,  4,  4,  4},/* a1 	 and c */
        {   4,  4,  4,  4},/* a2 	 and d */
        {   4,  4,  4,  4},/* a3 	 and e */
        {   4,  4,  4,  4},/* a4 	 and h */
        {   4,  4,  4,  4},/* a5 	 and l */
        {   7,  7,  7,  7},/* a6 	 and (hl) */
        {   4,  4,  4,  4},/* a7 	 and a */
        {   4,  4,  4,  4},/* a8 	 xor b */
        {   4,  4,  4,  4},/* a9 	 xor c */
        {   4,  4,  4,  4},/* aa 	 xor d */
        {   4,  4,  4,  4},/* ab 	 xor e */
        {   4,  4,  4,  4},/* ac 	 xor h */
        {   4,  4,  4,  4},/* ad 	 xor l */
        {   7,  7,  7,  7},/* ae 	 xor (hl) */
        {   4,  4,  4,  4},/* af 	 xor a */
        {   4,  4,  4,  4},/* b0 	 or b */
        {   4,  4,  4,  4},/* b1 	 or c */
        {   4,  4,  4,  4},/* b2 	 or d */
        {   4,  4,  4,  4},/* b3 	 or e */
        {   4,  4,  4,  4},/* b4 	 or h */
        {   4,  4,  4,  4},/* b5 	 or l */
        {   7,  7,  7,  7},/* b6 	 or (hl) */
        {   4,  4,  4,  4},/* b7 	 or a */
        {   4,  4,  4,  4},/* b8 	 cp b */
        {   4,  4,  4,  4},/* b9 	 cp c */
        {   4,  4,  4,  4},/* ba 	 cp d */
        {   4,  4,  4,  4},/* bb 	 cp e */
        {   4,  4,  4,  4},/* bc 	 cp h */
        {   4,  4,  4,  4},/* bd 	 cp l */
        {   7,  7,  7,  7},/* be 	 cp (hl) */
        {   4,  4,  4,  4},/* bf 	 cp a */
        {   5, 11,  5, 11},/* c0 	 ret nz */
        {  10, 10, 10, 10},/* c1 	 pop bc */
        {  10, 10, 10, 10},/* c2 	 jp nz,%s */
        {  10, 10, 10, 10},/* c3 	 jp %s */
        {  10, 17, 11, 17},/* c4 	 call nz,%s */
        {  11, 11, 11, 11},/* c5 	 push bc */
        {   7,  7,  7,  7},/* c6 	 add a,%s */
        {  11, 11, 11, 11},/* c7 	 rst %s */
        {   5, 11,  5, 11},/* c8 	 ret z */
        {  10, 10, 10, 10},/* c9 	 ret */
        {  10, 10, 10, 10},/* ca 	 jp z,%s */
        {   0,  0, 10, 10},/* cb 	 0,				0 # */
        {  10, 17, 11, 17},/* cc 	 call z,%s */
        {  17, 17, 17, 17},/* cd 	 call %s */
        {   7,  7,  7,  7},/* ce 	 adc a,%s */
        {  11, 11, 11, 11},/* cf 	 rst %s */
        {   5, 11,  5, 11},/* d0 	 ret nc */
        {  10, 10, 10, 10},/* d1 	 pop de */
        {  10, 10, 10, 10},/* d2 	 jp nc,%s */
        {  11, 11, 10, 10},/* d3 	 out (%s),a */
        {  10, 17, 11, 17},/* d4 	 call nc,%s */
        {  11, 11, 11, 11},/* d5 	 push de */
        {   7,  7,  7,  7},/* d6 	 sub %s */
        {  11, 11, 11, 11},/* d7 	 rst %s */
        {   5, 11,  5, 11},/* d8 	 ret c */
        {   4,  4, 10, 10},/* d9 	 exx */
        {  10, 10, 10, 10},/* da 	 jp c,%s */
        {  11, 11, 10, 10},/* db 	 in a,(%s) */
        {  10, 17, 11, 17},/* dc 	 call c,%s */
        {   0,  0, 17, 17},/* dd 	 0,				1 # */
        {   7,  7,  7,  7},/* de 	 sbc a,%s */
        {  11, 11, 11, 11},/* df 	 rst %s */
        {   5, 11,  5, 11},/* e0 	 ret po */
        {  10, 10, 10, 10},/* e1 	 pop hl */
        {  10, 10, 10, 10},/* e2 	 jp po,%s */
        {  19, 19, 18, 18},/* e3 	 ex (sp),hl */
        {  10, 17, 11, 17},/* e4 	 call po,%s */
        {  11, 11, 11, 11},/* e5 	 push hl */
        {   7,  7,  7,  7},/* e6 	 and %s */
        {  11, 11, 11, 11},/* e7 	 rst %s */
        {   5, 11,  5, 11},/* e8 	 ret pe */
        {   4,  4,  5,  5},/* e9 	 jp (hl) */
        {  10, 10, 10, 10},/* ea 	 jp pe,%s */
        {   4,  4,  4,  4},/* eb 	 ex de,hl */
        {  10, 17, 11, 17},/* ec 	 call pe,%s */
        {   0,  0, 17, 17},/* ed 	 0,				2 # */
        {   7,  7,  7,  7},/* ee 	 xor %s */
        {  11, 11, 11, 11},/* ef 	 rst %s */
        {   5, 11,  5, 11},/* f0 	 ret p */
        {  10, 10, 10, 10},/* f1 	 pop af */
        {  10, 10, 10, 10},/* f2 	 jp p,%s */
        {   4,  4,  4,  4},/* f3 	 di */
        {  10, 17, 11, 17},/* f4 	 call p,%s */
        {  11, 11, 11, 11},/* f5 	 push af */
        {   7,  7,  7,  7},/* f6 	 or %s */
        {  11, 11, 11, 11},/* f7 	 rst %s */
        {   5, 11,  5, 11},/* f8 	 ret m */
        {   6,  6,  5,  5},/* f9 	 ld sp,hl */
        {  10, 10, 10, 10},/* fa 	 jp m,%s */
        {   4,  4,  4,  4},/* fb 	 ei */
        {  10, 17, 11, 17},/* fc 	 call m,%s */
        {   0,  0, 17, 17},/* fd 	 0,				1 # */
        {   7,  7,  7,  7},/* fe 	 cp %s */
        {  11, 11, 11, 11} /* ff 	 rst %s */
    },{
        {   8,  8,  0,  0},/* cb00 	 rlc b */
        {   8,  8,  0,  0},/* cb01 	 rlc c */
        {   8,  8,  0,  0},/* cb02 	 rlc d */
        {   8,  8,  0,  0},/* cb03 	 rlc e */
        {   8,  8,  0,  0},/* cb04 	 rlc h */
        {   8,  8,  0,  0},/* cb05 	 rlc l */
        {  15, 15,  0,  0},/* cb06 	 rlc (hl) */
        {   8,  8,  0,  0},/* cb07 	 rlc a */
        {   8,  8,  0,  0},/* cb08 	 rrc b */
        {   8,  8,  0,  0},/* cb09 	 rrc c */
        {   8,  8,  0,  0},/* cb0a 	 rrc d */
        {   8,  8,  0,  0},/* cb0b 	 rrc e */
        {   8,  8,  0,  0},/* cb0c 	 rrc h */
        {   8,  8,  0,  0},/* cb0d 	 rrc l */
        {  15, 15,  0,  0},/* cb0e 	 rrc (hl) */
        {   8,  8,  0,  0},/* cb0f 	 rrc a */
        {   8,  8,  0,  0},/* cb10 	 rl b */
        {   8,  8,  0,  0},/* cb11 	 rl c */
        {   8,  8,  0,  0},/* cb12 	 rl d */
        {   8,  8,  0,  0},/* cb13 	 rl e */
        {   8,  8,  0,  0},/* cb14 	 rl h */
        {   8,  8,  0,  0},/* cb15 	 rl l */
        {  15, 15,  0,  0},/* cb16 	 rl (hl) */
        {   8,  8,  0,  0},/* cb17 	 rl a */
        {   8,  8,  0,  0},/* cb18 	 rr b */
        {   8,  8,  0,  0},/* cb19 	 rr c */
        {   8,  8,  0,  0},/* cb1a 	 rr d */
        {   8,  8,  0,  0},/* cb1b 	 rr e */
        {   8,  8,  0,  0},/* cb1c 	 rr h */
        {   8,  8,  0,  0},/* cb1d 	 rr l */
        {  15, 15,  0,  0},/* cb1e 	 rr (hl) */
        {   8,  8,  0,  0},/* cb1f 	 rr a */
        {   8,  8,  0,  0},/* cb20 	 sla b */
        {   8,  8,  0,  0},/* cb21 	 sla c */
        {   8,  8,  0,  0},/* cb22 	 sla d */
        {   8,  8,  0,  0},/* cb23 	 sla e */
        {   8,  8,  0,  0},/* cb24 	 sla h */
        {   8,  8,  0,  0},/* cb25 	 sla l */
        {  15, 15,  0,  0},/* cb26 	 sla (hl) */
        {   8,  8,  0,  0},/* cb27 	 sla a */
        {   8,  8,  0,  0},/* cb28 	 sra b */
        {   8,  8,  0,  0},/* cb29 	 sra c */
        {   8,  8,  0,  0},/* cb2a 	 sra d */
        {   8,  8,  0,  0},/* cb2b 	 sra e */
        {   8,  8,  0,  0},/* cb2c 	 sra h */
        {   8,  8,  0,  0},/* cb2d 	 sra l */
        {  15, 15,  0,  0},/* cb2e 	 sra (hl) */
        {   8,  8,  0,  0},/* cb2f 	 sra a */
        {   8,  8,  0,  0},/* cb30 	 sl1 b */
        {   8,  8,  0,  0},/* cb31 	 sl1 c */
        {   8,  8,  0,  0},/* cb32 	 sl1 d */
        {   8,  8,  0,  0},/* cb33 	 sl1 e */
        {   8,  8,  0,  0},/* cb34 	 sl1 h */
        {   8,  8,  0,  0},/* cb35 	 sl1 l */
        {  15, 15,  0,  0},/* cb36 	 sl1 (hl) */
        {   8,  8,  0,  0},/* cb37 	 sl1 a */
        {   8,  8,  0,  0},/* cb38 	 srl b */
        {   8,  8,  0,  0},/* cb39 	 srl c */
        {   8,  8,  0,  0},/* cb3a 	 srl d */
        {   8,  8,  0,  0},/* cb3b 	 srl e */
        {   8,  8,  0,  0},/* cb3c 	 srl h */
        {   8,  8,  0,  0},/* cb3d 	 srl l */
        {  15, 15,  0,  0},/* cb3e 	 srl (hl) */
        {   8,  8,  0,  0},/* cb3f 	 srl a */
        {   8,  8,  0,  0},/* cb40 	 bit 0,b */
        {   8,  8,  0,  0},/* cb41 	 bit 0,c */
        {   8,  8,  0,  0},/* cb42 	 bit 0,d */
        {   8,  8,  0,  0},/* cb43 	 bit 0,e */
        {   8,  8,  0,  0},/* cb44 	 bit 0,h */
        {   8,  8,  0,  0},/* cb45 	 bit 0,l */
        {  12, 12,  0,  0},/* cb46 	 bit 0,(hl) */
        {   8,  8,  0,  0},/* cb47 	 bit 0,a */
        {   8,  8,  0,  0},/* cb48 	 bit 1,b */
        {   8,  8,  0,  0},/* cb49 	 bit 1,c */
        {   8,  8,  0,  0},/* cb4a 	 bit 1,d */
        {   8,  8,  0,  0},/* cb4b 	 bit 1,e */
        {   8,  8,  0,  0},/* cb4c 	 bit 1,h */
        {   8,  8,  0,  0},/* cb4d 	 bit 1,l */
        {  12, 12,  0,  0},/* cb4e 	 bit 1,(hl) */
        {   8,  8,  0,  0},/* cb4f 	 bit 1,a */
        {   8,  8,  0,  0},/* cb50 	 bit 2,b */
        {   8,  8,  0,  0},/* cb51 	 bit 2,c */
        {   8,  8,  0,  0},/* cb52 	 bit 2,d */
        {   8,  8,  0,  0},/* cb53 	 bit 2,e */
        {   8,  8,  0,  0},/* cb54 	 bit 2,h */
        {   8,  8,  0,  0},/* cb55 	 bit 2,l */
        {  12, 12,  0,  0},/* cb56 	 bit 2,(hl) */
        {   8,  8,  0,  0},/* cb57 	 bit 2,a */
        {   8,  8,  0,  0},/* cb58 	 bit 3,b */
        {   8,  8,  0,  0},/* cb59 	 bit 3,c */
        {   8,  8,  0,  0},/* cb5a 	 bit 3,d */
        {   8,  8,  0,  0},/* cb5b 	 bit 3,e */
        {   8,  8,  0,  0},/* cb5c 	 bit 3,h */
        {   8,  8,  0,  0},/* cb5d 	 bit 3,l */
        {  12, 12,  0,  0},/* cb5e 	 bit 3,(hl) */
        {   8,  8,  0,  0},/* cb5f 	 bit 3,a */
        {   8,  8,  0,  0},/* cb60 	 bit 4,b */
        {   8,  8,  0,  0},/* cb61 	 bit 4,c */
        {   8,  8,  0,  0},/* cb62 	 bit 4,d */
        {   8,  8,  0,  0},/* cb63 	 bit 4,e */
        {   8,  8,  0,  0},/* cb64 	 bit 4,h */
        {   8,  8,  0,  0},/* cb65 	 bit 4,l */
        {  12, 12,  0,  0},/* cb66 	 bit 4,(hl) */
        {   8,  8,  0,  0},/* cb67 	 bit 4,a */
        {   8,  8,  0,  0},/* cb68 	 bit 5,b */
        {   8,  8,  0,  0},/* cb69 	 bit 5,c */
        {   8,  8,  0,  0},/* cb6a 	 bit 5,d */
        {   8,  8,  0,  0},/* cb6b 	 bit 5,e */
        {   8,  8,  0,  0},/* cb6c 	 bit 5,h */
        {   8,  8,  0,  0},/* cb6d 	 bit 5,l */
        {  12, 12,  0,  0},/* cb6e 	 bit 5,(hl) */
        {   8,  8,  0,  0},/* cb6f 	 bit 5,a */
        {   8,  8,  0,  0},/* cb70 	 bit 6,b */
        {   8,  8,  0,  0},/* cb71 	 bit 6,c */
        {   8,  8,  0,  0},/* cb72 	 bit 6,d */
        {   8,  8,  0,  0},/* cb73 	 bit 6,e */
        {   8,  8,  0,  0},/* cb74 	 bit 6,h */
        {   8,  8,  0,  0},/* cb75 	 bit 6,l */
        {  12, 12,  0,  0},/* cb76 	 bit 6,(hl) */
        {   8,  8,  0,  0},/* cb77 	 bit 6,a */
        {   8,  8,  0,  0},/* cb78 	 bit 7,b */
        {   8,  8,  0,  0},/* cb79 	 bit 7,c */
        {   8,  8,  0,  0},/* cb7a 	 bit 7,d */
        {   8,  8,  0,  0},/* cb7b 	 bit 7,e */
        {   8,  8,  0,  0},/* cb7c 	 bit 7,h */
        {   8,  8,  0,  0},/* cb7d 	 bit 7,l */
        {  12, 12,  0,  0},/* cb7e 	 bit 7,(hl) */
        {   8,  8,  0,  0},/* cb7f 	 bit 7,a */
        {   8,  8,  0,  0},/* cb80 	 res 0,b */
        {   8,  8,  0,  0},/* cb81 	 res 0,c */
        {   8,  8,  0,  0},/* cb82 	 res 0,d */
        {   8,  8,  0,  0},/* cb83 	 res 0,e */
        {   8,  8,  0,  0},/* cb84 	 res 0,h */
        {   8,  8,  0,  0},/* cb85 	 res 0,l */
        {  15, 15,  0,  0},/* cb86 	 res 0,(hl) */
        {   8,  8,  0,  0},/* cb87 	 res 0,a */
        {   8,  8,  0,  0},/* cb88 	 res 1,b */
        {   8,  8,  0,  0},/* cb89 	 res 1,c */
        {   8,  8,  0,  0},/* cb8a 	 res 1,d */
        {   8,  8,  0,  0},/* cb8b 	 res 1,e */
        {   8,  8,  0,  0},/* cb8c 	 res 1,h */
        {   8,  8,  0,  0},/* cb8d 	 res 1,l */
        {  15, 15,  0,  0},/* cb8e 	 res 1,(hl) */
        {   8,  8,  0,  0},/* cb8f 	 res 1,a */
        {   8,  8,  0,  0},/* cb90 	 res 2,b */
        {   8,  8,  0,  0},/* cb91 	 res 2,c */
        {   8,  8,  0,  0},/* cb92 	 res 2,d */
        {   8,  8,  0,  0},/* cb93 	 res 2,e */
        {   8,  8,  0,  0},/* cb94 	 res 2,h */
        {   8,  8,  0,  0},/* cb95 	 res 2,l */
        {  15, 15,  0,  0},/* cb96 	 res 2,(hl) */
        {   8,  8,  0,  0},/* cb97 	 res 2,a */
        {   8,  8,  0,  0},/* cb98 	 res 3,b */
        {   8,  8,  0,  0},/* cb99 	 res 3,c */
        {   8,  8,  0,  0},/* cb9a 	 res 3,d */
        {   8,  8,  0,  0},/* cb9b 	 res 3,e */
        {   8,  8,  0,  0},/* cb9c 	 res 3,h */
        {   8,  8,  0,  0},/* cb9d 	 res 3,l */
        {  15, 15,  0,  0},/* cb9e 	 res 3,(hl) */
        {   8,  8,  0,  0},/* cb9f 	 res 3,a */
        {   8,  8,  0,  0},/* cba0 	 res 4,b */
        {   8,  8,  0,  0},/* cba1 	 res 4,c */
        {   8,  8,  0,  0},/* cba2 	 res 4,d */
        {   8,  8,  0,  0},/* cba3 	 res 4,e */
        {   8,  8,  0,  0},/* cba4 	 res 4,h */
        {   8,  8,  0,  0},/* cba5 	 res 4,l */
        {  15, 15,  0,  0},/* cba6 	 res 4,(hl) */
        {   8,  8,  0,  0},/* cba7 	 res 4,a */
        {   8,  8,  0,  0},/* cba8 	 res 5,b */
        {   8,  8,  0,  0},/* cba9 	 res 5,c */
        {   8,  8,  0,  0},/* cbaa 	 res 5,d */
        {   8,  8,  0,  0},/* cbab 	 res 5,e */
        {   8,  8,  0,  0},/* cbac 	 res 5,h */
        {   8,  8,  0,  0},/* cbad 	 res 5,l */
        {  15, 15,  0,  0},/* cbae 	 res 5,(hl) */
        {   8,  8,  0,  0},/* cbaf 	 res 5,a */
        {   8,  8,  0,  0},/* cbb0 	 res 6,b */
        {   8,  8,  0,  0},/* cbb1 	 res 6,c */
        {   8,  8,  0,  0},/* cbb2 	 res 6,d */
        {   8,  8,  0,  0},/* cbb3 	 res 6,e */
        {   8,  8,  0,  0},/* cbb4 	 res 6,h */
        {   8,  8,  0,  0},/* cbb5 	 res 6,l */
        {  15, 15,  0,  0},/* cbb6 	 res 6,(hl) */
        {   8,  8,  0,  0},/* cbb7 	 res 6,a */
        {   8,  8,  0,  0},/* cbb8 	 res 7,b */
        {   8,  8,  0,  0},/* cbb9 	 res 7,c */
        {   8,  8,  0,  0},/* cbba 	 res 7,d */
        {   8,  8,  0,  0},/* cbbb 	 res 7,e */
        {   8,  8,  0,  0},/* cbbc 	 res 7,h */
        {   8,  8,  0,  0},/* cbbd 	 res 7,l */
        {  15, 15,  0,  0},/* cbbe 	 res 7,(hl) */
        {   8,  8,  0,  0},/* cbbf 	 res 7,a */
        {   8,  8,  0,  0},/* cbc0 	 set 0,b */
        {   8,  8,  0,  0},/* cbc1 	 set 0,c */
        {   8,  8,  0,  0},/* cbc2 	 set 0,d */
        {   8,  8,  0,  0},/* cbc3 	 set 0,e */
        {   8,  8,  0,  0},/* cbc4 	 set 0,h */
        {   8,  8,  0,  0},/* cbc5 	 set 0,l */
        {  15, 15,  0,  0},/* cbc6 	 set 0,(hl) */
        {   8,  8,  0,  0},/* cbc7 	 set 0,a */
        {   8,  8,  0,  0},/* cbc8 	 set 1,b */
        {   8,  8,  0,  0},/* cbc9 	 set 1,c */
        {   8,  8,  0,  0},/* cbca 	 set 1,d */
        {   8,  8,  0,  0},/* cbcb 	 set 1,e */
        {   8,  8,  0,  0},/* cbcc 	 set 1,h */
        {   8,  8,  0,  0},/* cbcd 	 set 1,l */
        {  15, 15,  0,  0},/* cbce 	 set 1,(hl) */
        {   8,  8,  0,  0},/* cbcf 	 set 1,a */
        {   8,  8,  0,  0},/* cbd0 	 set 2,b */
        {   8,  8,  0,  0},/* cbd1 	 set 2,c */
        {   8,  8,  0,  0},/* cbd2 	 set 2,d */
        {   8,  8,  0,  0},/* cbd3 	 set 2,e */
        {   8,  8,  0,  0},/* cbd4 	 set 2,h */
        {   8,  8,  0,  0},/* cbd5 	 set 2,l */
        {  15, 15,  0,  0},/* cbd6 	 set 2,(hl) */
        {   8,  8,  0,  0},/* cbd7 	 set 2,a */
        {   8,  8,  0,  0},/* cbd8 	 set 3,b */
        {   8,  8,  0,  0},/* cbd9 	 set 3,c */
        {   8,  8,  0,  0},/* cbda 	 set 3,d */
        {   8,  8,  0,  0},/* cbdb 	 set 3,e */
        {   8,  8,  0,  0},/* cbdc 	 set 3,h */
        {   8,  8,  0,  0},/* cbdd 	 set 3,l */
        {  15, 15,  0,  0},/* cbde 	 set 3,(hl) */
        {   8,  8,  0,  0},/* cbdf 	 set 3,a */
        {   8,  8,  0,  0},/* cbe0 	 set 4,b */
        {   8,  8,  0,  0},/* cbe1 	 set 4,c */
        {   8,  8,  0,  0},/* cbe2 	 set 4,d */
        {   8,  8,  0,  0},/* cbe3 	 set 4,e */
        {   8,  8,  0,  0},/* cbe4 	 set 4,h */
        {   8,  8,  0,  0},/* cbe5 	 set 4,l */
        {  15, 15,  0,  0},/* cbe6 	 set 4,(hl) */
        {   8,  8,  0,  0},/* cbe7 	 set 4,a */
        {   8,  8,  0,  0},/* cbe8 	 set 5,b */
        {   8,  8,  0,  0},/* cbe9 	 set 5,c */
        {   8,  8,  0,  0},/* cbea 	 set 5,d */
        {   8,  8,  0,  0},/* cbeb 	 set 5,e */
        {   8,  8,  0,  0},/* cbec 	 set 5,h */
        {   8,  8,  0,  0},/* cbed 	 set 5,l */
        {  15, 15,  0,  0},/* cbee 	 set 5,(hl) */
        {   8,  8,  0,  0},/* cbef 	 set 5,a */
        {   8,  8,  0,  0},/* cbf0 	 set 6,b */
        {   8,  8,  0,  0},/* cbf1 	 set 6,c */
        {   8,  8,  0,  0},/* cbf2 	 set 6,d */
        {   8,  8,  0,  0},/* cbf3 	 set 6,e */
        {   8,  8,  0,  0},/* cbf4 	 set 6,h */
        {   8,  8,  0,  0},/* cbf5 	 set 6,l */
        {  15, 15,  0,  0},/* cbf6 	 set 6,(hl) */
        {   8,  8,  0,  0},/* cbf7 	 set 6,a */
        {   8,  8,  0,  0},/* cbf8 	 set 7,b */
        {   8,  8,  0,  0},/* cbf9 	 set 7,c */
        {   8,  8,  0,  0},/* cbfa 	 set 7,d */
        {   8,  8,  0,  0},/* cbfb 	 set 7,e */
        {   8,  8,  0,  0},/* cbfc 	 set 7,h */
        {   8,  8,  0,  0},/* cbfd 	 set 7,l */
        {  15, 15,  0,  0},/* cbfe 	 set 7,(hl) */
        {   8,  8,  0,  0} /* cbff 	 set 7,a */
    },{
        {   4,  4,  0,  0},/* dd00 fd00 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd01 fd01 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd02 fd02 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd03 fd03 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd04 fd04 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd05 fd05 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd06 fd06 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd07 fd07 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd08 fd08 	 pfix,				UNDOC | NOEFF # */
        {  15, 15,  0,  0},/* dd09 fd09 	 add ix,bc */
        {   4,  4,  0,  0},/* dd0a fd0a 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd0b fd0b 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd0c fd0c 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd0d fd0d 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd0e fd0e 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd0f fd0f 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd10 fd10 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd11 fd11 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd12 fd12 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd13 fd13 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd14 fd14 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd15 fd15 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd16 fd16 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd17 fd17 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd18 fd18 	 pfix,				UNDOC | NOEFF # */
        {  15, 15,  0,  0},/* dd19 fd19 	 add ix,de */
        {   4,  4,  0,  0},/* dd1a fd1a 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd1b fd1b 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd1c fd1c 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd1d fd1d 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd1e fd1e 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd1f fd1f 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd20 fd20 	 pfix,				UNDOC | NOEFF # */
        {  14, 14,  0,  0},/* dd21 fd21 	 ld ix,%s */
        {  20, 20,  0,  0},/* dd22 fd22 	 ld (%s),ix */
        {  10, 10,  0,  0},/* dd23 fd23 	 inc ix */
        {   8,  8,  0,  0},/* dd24 fd24 	 inc ixh */
        {   8,  8,  0,  0},/* dd25 fd25 	 dec ixh */
        {  11, 11,  0,  0},/* dd26 fd26 	 ld ixh,%s */
        {   4,  4,  0,  0},/* dd27 fd27 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd28 fd28 	 pfix,				UNDOC | NOEFF # */
        {  15, 15,  0,  0},/* dd29 fd29 	 add ix,ix */
        {  20, 20,  0,  0},/* dd2a fd2a 	 ld ix,(%s) */
        {  10, 10,  0,  0},/* dd2b fd2b 	 dec ix */
        {   8,  8,  0,  0},/* dd2c fd2c 	 inc ixl */
        {   8,  8,  0,  0},/* dd2d fd2d 	 dec ixl */
        {  11, 11,  0,  0},/* dd2e fd2e 	 ld ixl,%s */
        {   4,  4,  0,  0},/* dd2f fd2f 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd30 fd30 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd31 fd31 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd32 fd32 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd33 fd33 	 pfix,				UNDOC | NOEFF # */
        {  23, 23,  0,  0},/* dd34 fd34 	 inc (ix%s) */
        {  23, 23,  0,  0},/* dd35 fd35 	 dec (ix%s) */
        {  19, 19,  0,  0},/* dd36 fd36 	 ld (ix%s),%s */
        {   4,  4,  0,  0},/* dd37 fd37 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd38 fd38 	 pfix,				UNDOC | NOEFF # */
        {  15, 15,  0,  0},/* dd39 fd39 	 add ix,sp */
        {   4,  4,  0,  0},/* dd3a fd3a 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd3b fd3b 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd3c fd3c 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd3d fd3d 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd3e fd3e 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd3f fd3f 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd40 fd40 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd41 fd41 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd42 fd42 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd43 fd43 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dd44 fd44 	 ld b,ixh */
        {   8,  8,  0,  0},/* dd45 fd45 	 ld b,ixl */
        {  19, 19,  0,  0},/* dd46 fd46 	 ld b,(ix%s) */
        {   4,  4,  0,  0},/* dd47 fd47 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd48 fd48 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd49 fd49 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd4a fd4a 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd4b fd4b 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dd4c fd4c 	 ld c,ixh */
        {   8,  8,  0,  0},/* dd4d fd4d 	 ld c,ixl */
        {  19, 19,  0,  0},/* dd4e fd4e 	 ld c,(ix%s) */
        {   4,  4,  0,  0},/* dd4f fd4f 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd50 fd50 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd51 fd51 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd52 fd52 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd53 fd53 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dd54 fd54 	 ld d,ixh */
        {   8,  8,  0,  0},/* dd55 fd55 	 ld d,ixl */
        {  19, 19,  0,  0},/* dd56 fd56 	 ld d,(ix%s) */
        {   4,  4,  0,  0},/* dd57 fd57 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd58 fd58 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd59 fd59 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd5a fd5a 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd5b fd5b 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dd5c fd5c 	 ld e,ixh */
        {   8,  8,  0,  0},/* dd5d fd5d 	 ld e,ixl */
        {  19, 19,  0,  0},/* dd5e fd5e 	 ld e,(ix%s) */
        {   4,  4,  0,  0},/* dd5f fd5f 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dd60 fd60 	 ld ixh,b */
        {   8,  8,  0,  0},/* dd61 fd61 	 ld ixh,c */
        {   8,  8,  0,  0},/* dd62 fd62 	 ld ixh,d */
        {   8,  8,  0,  0},/* dd63 fd63 	 ld ixh,e */
        {   8,  8,  0,  0},/* dd64 fd64 	 ld ixh,ixh */
        {   8,  8,  0,  0},/* dd65 fd65 	 ld ixh,ixl */
        {  19, 19,  0,  0},/* dd66 fd66 	 ld h,(ix%s) */
        {   8,  8,  0,  0},/* dd67 fd67 	 ld ixh,a */
        {   8,  8,  0,  0},/* dd68 fd68 	 ld ixl,b */
        {   8,  8,  0,  0},/* dd69 fd69 	 ld ixl,c */
        {   8,  8,  0,  0},/* dd6a fd6a 	 ld ixl,d */
        {   8,  8,  0,  0},/* dd6b fd6b 	 ld ixl,e */
        {   8,  8,  0,  0},/* dd6c fd6c 	 ld ixl,ixh */
        {   8,  8,  0,  0},/* dd6d fd6d 	 ld ixl,ixl */
        {  19, 19,  0,  0},/* dd6e fd6e 	 ld l,(ix%s) */
        {   8,  8,  0,  0},/* dd6f fd6f 	 ld ixl,a */
        {  19, 19,  0,  0},/* dd70 fd70 	 ld (ix%s),b */
        {  19, 19,  0,  0},/* dd71 fd71 	 ld (ix%s),c */
        {  19, 19,  0,  0},/* dd72 fd72 	 ld (ix%s),d */
        {  19, 19,  0,  0},/* dd73 fd73 	 ld (ix%s),e */
        {  19, 19,  0,  0},/* dd74 fd74 	 ld (ix%s),h */
        {  19, 19,  0,  0},/* dd75 fd75 	 ld (ix%s),l */
        {   4,  4,  0,  0},/* dd76 fd76 	 pfix,				UNDOC | NOEFF # */
        {  19, 19,  0,  0},/* dd77 fd77 	 ld (ix%s),a */
        {   4,  4,  0,  0},/* dd78 fd78 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd79 fd79 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd7a fd7a 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd7b fd7b 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dd7c fd7c 	 ld a,ixh */
        {   8,  8,  0,  0},/* dd7d fd7d 	 ld a,ixl */
        {  19, 19,  0,  0},/* dd7e fd7e 	 ld a,(ix%s) */
        {   4,  4,  0,  0},/* dd7f fd7f 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd80 fd80 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd81 fd81 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd82 fd82 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd83 fd83 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dd84 fd84 	 add a,ixh */
        {   8,  8,  0,  0},/* dd85 fd85 	 add a,ixl */
        {  19, 19,  0,  0},/* dd86 fd86 	 add a,(ix%s) */
        {   4,  4,  0,  0},/* dd87 fd87 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd88 fd88 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd89 fd89 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd8a fd8a 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd8b fd8b 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dd8c fd8c 	 adc a,ixh */
        {   8,  8,  0,  0},/* dd8d fd8d 	 adc a,ixl */
        {  19, 19,  0,  0},/* dd8e fd8e 	 adc a,(ix%s) */
        {   4,  4,  0,  0},/* dd8f fd8f 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd90 fd90 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd91 fd91 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd92 fd92 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd93 fd93 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dd94 fd94 	 sub ixh */
        {   8,  8,  0,  0},/* dd95 fd95 	 sub ixl */
        {  19, 19,  0,  0},/* dd96 fd96 	 sub (ix%s) */
        {   4,  4,  0,  0},/* dd97 fd97 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd98 fd98 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd99 fd99 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd9a fd9a 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dd9b fd9b 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dd9c fd9c 	 sbc ixh */
        {   8,  8,  0,  0},/* dd9d fd9d 	 sbx ixl */
        {  19, 19,  0,  0},/* dd9e fd9e 	 sbc a,(ix%s) */
        {   4,  4,  0,  0},/* dd9f fd9f 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dda0 fda0 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dda1 fda1 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dda2 fda2 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dda3 fda3 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dda4 fda4 	 and ixh */
        {   8,  8,  0,  0},/* dda5 fda5 	 and ixl */
        {  19, 19,  0,  0},/* dda6 fda6 	 and (ix%s) */
        {   4,  4,  0,  0},/* dda7 fda7 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dda8 fda8 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dda9 fda9 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddaa fdaa 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddab fdab 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* ddac fdac 	 xor ixh */
        {   8,  8,  0,  0},/* ddad fdad 	 xor ixl */
        {  19, 19,  0,  0},/* ddae fdae 	 xor (ix%s) */
        {   4,  4,  0,  0},/* ddaf fdaf 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddb0 fdb0 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddb1 fdb1 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddb2 fdb2 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddb3 fdb3 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* ddb4 fdb4 	 or ixh */
        {   8,  8,  0,  0},/* ddb5 fdb5 	 or ixl */
        {  19, 19,  0,  0},/* ddb6 fdb6 	 or (ix%s) */
        {   4,  4,  0,  0},/* ddb7 fdb7 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddb8 fdb8 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddb9 fdb9 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddba fdba 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddbb fdbb 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* ddbc fdbc 	 cp ixh */
        {   8,  8,  0,  0},/* ddbd fdbd 	 cp ixl */
        {  19, 19,  0,  0},/* ddbe fdbe 	 cp (ix%s) */
        {   4,  4,  0,  0},/* ddbf fdbf 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddc0 fdc0 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddc1 fdc1 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddc2 fdc2 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddc3 fdc3 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddc4 fdc4 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddc5 fdc5 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddc6 fdc6 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddc7 fdc7 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddc8 fdc8 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddc9 fdc9 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddca fdca 	 pfix,				UNDOC | NOEFF # */
        {   0,  0,  0,  0},/* ddcb fdcb 	 dd cb */
        {   4,  4,  0,  0},/* ddcc fdcc 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddcd fdcd 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddce fdce 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddcf fdcf 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddd0 fdd0 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddd1 fdd1 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddd2 fdd2 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddd3 fdd3 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddd4 fdd4 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddd5 fdd5 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddd6 fdd6 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddd7 fdd7 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddd8 fdd8 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddd9 fdd9 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddda fdda 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dddb fddb 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dddc fddc 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dddd fddd 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddde fdde 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dddf fddf 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dde0 fde0 	 pfix,				UNDOC | NOEFF # */
        {  14, 14,  0,  0},/* dde1 fde1 	 pop ix */
        {   4,  4,  0,  0},/* dde2 fde2 	 pfix,				UNDOC | NOEFF # */
        {  23, 23,  0,  0},/* dde3 fde3 	 ex (sp),ix */
        {   4,  4,  0,  0},/* dde4 fde4 	 pfix,				UNDOC | NOEFF # */
        {  15, 15,  0,  0},/* dde5 fde5 	 push ix */
        {   4,  4,  0,  0},/* dde6 fde6 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dde7 fde7 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dde8 fde8 	 pfix,				UNDOC | NOEFF # */
        {   8,  8,  0,  0},/* dde9 fde9 	 jp (ix) */
        {   4,  4,  0,  0},/* ddea fdea 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* eb 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddec fdec 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* dded fded 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddee fdee 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddef fdef 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddf0 fdf0 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddf1 fdf1 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddf2 fdf2 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddf3 fdf3 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddf4 fdf4 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddf5 fdf5 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddf6 fdf6 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddf7 fdf7 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddf8 fdf8 	 pfix,				UNDOC | NOEFF # */
        {  10, 10,  0,  0},/* ddf9 fdf9 	 ld sp,ix */
        {   4,  4,  0,  0},/* ddfa fdfa 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddfb fdfb 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddfc fdfc 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddfd fdfd 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0},/* ddfe fdfe 	 pfix,				UNDOC | NOEFF # */
        {   4,  4,  0,  0} /* ddff fdff 	 pfix,				UNDOC | NOEFF # */
    },{
        {   8,  8,  0,  0},/* ed00 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed01 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed02 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed03 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed04 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed05 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed06 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed07 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed08 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed09 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed0a 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed0b 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed0c 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed0d 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed0e 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed0f 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed10 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed11 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed12 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed13 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed14 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed15 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed16 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed17 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed18 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed19 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed1a 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed1b 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed1c 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed1d 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed1e 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed1f 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed20 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed21 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed22 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed23 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed24 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed25 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed26 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed27 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed28 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed29 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed2a 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed2b 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed2c 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed2d 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed2e 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed2f 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed30 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed31 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed32 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed33 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed34 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed35 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed36 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed37 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed38 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed39 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed3a 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed3b 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed3c 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed3d 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed3e 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed3f 	 ednop,			UNDOC # */
        {  12, 12,  0,  0},/* ed40 	 in b,(c) */
        {  12, 12,  0,  0},/* ed41 	 out (c),b */
        {  15, 15,  0,  0},/* ed42 	 sbc hl,bc */
        {  20, 20,  0,  0},/* ed43 	 ld (%s),bc */
        {   8,  8,  0,  0},/* ed44 	 neg */
        {  14, 14,  0,  0},/* ed45 	 retn */
        {   8,  8,  0,  0},/* ed46 	 im 0 */
        {   9,  9,  0,  0},/* ed47 	 ld i,a */
        {  12, 12,  0,  0},/* ed48 	 in c,(c) */
        {  12, 12,  0,  0},/* ed49 	 out (c),c */
        {  15, 15,  0,  0},/* ed4a 	 adc hl,bc */
        {  20, 20,  0,  0},/* ed4b 	 ld bc,(%s) */
        {   8,  8,  0,  0},/* ed4c 	 neg */
        {  14, 14,  0,  0},/* ed4d 	 reti */
        {   8,  8,  0,  0},/* ed4e 	 im 0 */
        {   9,  9,  0,  0},/* ed4f 	 ld r,a */
        {  12, 12,  0,  0},/* ed50 	 in d,(c) */
        {  12, 12,  0,  0},/* ed51 	 out (c),d */
        {  15, 15,  0,  0},/* ed52 	 sbc hl,de */
        {  20, 20,  0,  0},/* ed53 	 ld (%s),de */
        {   8,  8,  0,  0},/* ed54 	 neg */
        {  14, 14,  0,  0},/* ed55 	 retn */
        {   8,  8,  0,  0},/* ed56 	 im 1 */
        {   9,  9,  0,  0},/* ed57 	 ld a,i */
        {  12, 12,  0,  0},/* ed58 	 in e,(c) */
        {  12, 12,  0,  0},/* ed59 	 out (c),e */
        {  15, 15,  0,  0},/* ed5a 	 adc hl,de */
        {  20, 20,  0,  0},/* ed5b 	 ld de,(%s) */
        {   8,  8,  0,  0},/* ed5c 	 neg */
        {  14, 14,  0,  0},/* ed5d 	 retn */
        {   8,  8,  0,  0},/* ed5e 	 im 2 */
        {   9,  9,  0,  0},/* ed5f 	 ld a,r */
        {  12, 12,  0,  0},/* ed60 	 in h,(c) */
        {  12, 12,  0,  0},/* ed61 	 out (c),h */
        {  15, 15,  0,  0},/* ed62 	 sbc hl,hl */
        {  20, 20,  0,  0},/* ed63 	 ld (%s),hl */
        {   8,  8,  0,  0},/* ed64 	 neg */
        {  14, 14,  0,  0},/* ed65 	 retn */
        {   8,  8,  0,  0},/* ed66 	 im 0 */
        {  18, 18,  0,  0},/* ed67 	 rrd */
        {  12, 12,  0,  0},/* ed68 	 in l,(c) */
        {  12, 12,  0,  0},/* ed69 	 out (c),l */
        {  15, 15,  0,  0},/* ed6a 	 adc hl,hl */
        {  20, 20,  0,  0},/* ed6b 	 ld hl,(%s) */
        {   8,  8,  0,  0},/* ed6c 	 neg */
        {  14, 14,  0,  0},/* ed6d 	 retn */
        {   8,  8,  0,  0},/* ed6e 	 im 0 */
        {  18, 18,  0,  0},/* ed6f 	 rld */
        {  12, 12,  0,  0},/* ed70 	 in (c) */
        {  12, 12,  0,  0},/* ed71 	 out (c),0 */
        {  15, 15,  0,  0},/* ed72 	 sbc hl,sp */
        {  20, 20,  0,  0},/* ed73 	 ld (%s),sp */
        {   8,  8,  0,  0},/* ed74 	 neg */
        {  14, 14,  0,  0},/* ed75 	 retn */
        {   8,  8,  0,  0},/* ed76 	 im 1 */
        {   8,  8,  0,  0},/* ed77 	 ednop,			UNDOC # */
        {  12, 12,  0,  0},/* ed78 	 in a,(c) */
        {  12, 12,  0,  0},/* ed79 	 out (c),a */
        {  15, 15,  0,  0},/* ed7a 	 adc hl,sp */
        {  20, 20,  0,  0},/* ed7b 	 ld sp,(%s) */
        {   8,  8,  0,  0},/* ed7c 	 neg */
        {  14, 14,  0,  0},/* ed7d 	 retn */
        {   8,  8,  0,  0},/* ed7e 	 im 2 */
        {   8,  8,  0,  0},/* ed7f 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed80 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed81 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed82 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed83 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed84 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed85 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed86 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed87 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed88 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed89 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed8a 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed8b 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed8c 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed8d 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed8e 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed8f 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed90 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed91 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed92 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed93 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed94 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed95 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed96 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed97 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed98 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed99 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed9a 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed9b 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed9c 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed9d 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed9e 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ed9f 	 ednop,			UNDOC # */
        {  16, 16,  0,  0},/* eda0 	 ldi */
        {  16, 16,  0,  0},/* eda1 	 cpi */
        {  16, 16,  0,  0},/* eda2 	 ini */
        {  16, 16,  0,  0},/* eda3 	 outi */
        {   8,  8,  0,  0},/* eda4 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* eda5 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* eda6 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* eda7 	 ednop,			UNDOC # */
        {  16, 16,  0,  0},/* eda8 	 ldd */
        {  16, 16,  0,  0},/* eda9 	 cpd */
        {  16, 16,  0,  0},/* edaa 	 ind */
        {  16, 16,  0,  0},/* edab 	 outd */
        {   8,  8,  0,  0},/* edac 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edad 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edae 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edaf 	 ednop,			UNDOC # */
        {  16, 21,  0,  0},/* edb0 	 ldir */
        {  16, 21,  0,  0},/* edb1 	 cpir */
        {  16, 21,  0,  0},/* edb2 	 inir */
        {  16, 21,  0,  0},/* edb3 	 otir */
        {   8,  8,  0,  0},/* edb4 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edb5 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edb6 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edb7 	 ednop,			UNDOC # */
        {  16, 21,  0,  0},/* edb8 	 lddr */
        {  16, 21,  0,  0},/* edb9 	 cpdr */
        {  16, 21,  0,  0},/* edba 	 indr */
        {  16, 21,  0,  0},/* edbb 	 otdr */
        {   8,  8,  0,  0},/* edbc 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edbd 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edbe 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edbf 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edc0 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edc1 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edc2 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edc3 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edc4 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edc5 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edc6 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edc7 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edc8 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edc9 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edca 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edcb 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edcc 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edcd 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edce 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edcf 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edd0 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edd1 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edd2 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edd3 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edd4 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edd5 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edd6 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edd7 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edd8 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edd9 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edda 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* eddb 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* eddc 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* eddd 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edde 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* eddf 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ede0 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ede1 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ede2 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ede3 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ede4 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ede5 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ede6 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ede7 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ede8 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* ede9 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edea 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edeb 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edec 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* eded 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edee 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edef 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edf0 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edf1 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edf2 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edf3 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edf4 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edf5 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edf6 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edf7 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edf8 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edf9 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edfa 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edfb 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edfc 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edfd 	 ednop,			UNDOC # */
        {   8,  8,  0,  0},/* edfe 	 ednop,			UNDOC # */
        {   8,  8,  0,  0} /* edff 	 ednop,			UNDOC # */
    }};
