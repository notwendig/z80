/*
 * Declaration file for the instruction Z80 opcode emulator.
 * Copyright (C) 2014  Juergen Willi Sievers @notwendiger.
 * Includes possible all documented and and undocumented opcodes.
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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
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
 * MANY THANKS TO Cristian Dinu thanks a lot your document has inspired me to go
 * this way by developing my own z80 instruction set simulator.
 *
 * An document by Cristian Dinu, compiled by using various sources of
 * information (see the acknowledgements section at
 * http://www.z80.info/decoding.htm).
 */

#ifndef Z80DECODER_H_
#define Z80DECODER_H_

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "Z80Bus.h"
#include "Z80Exception.h"

using namespace std;

/*
 * Type of emulation9p
 */
typedef enum {
    Zilog80,  //! simulate Zilog's Z80
    Intel8080 //! simulate Intel's 8080
} cputype_t;

class Z80 {
    friend class z80test;

  public:
    // construct one instance and assign it's emulation type.
    Z80(cputype_t type = Zilog80);

    // destroy cpu
    virtual ~Z80();

    // Get versions c_string.
    const char* version(void) const {
        return version_;
    }
    const char* copyright(void) const {
        return copyright_;
    }

    // Headline (Labels) for the disassembler output.
    static const char* const dis_label_;

    // Dump current cpu content on a stream.
    friend ostream& operator<<(ostream& os, const Z80& cpo);

    // bypass bus-signals to read memory without any state reflection.
    // Used by the disassembler..
    virtual uint8_t rmem(uint16_t /*addr*/) const {
        return 0xFF;
    }

    // Set program counter and do one instruction.
    // Returns address of next instruction.
    uint16_t step(uint16_t pc);

    // Do one instruction on current program counter.
    // Returns address of next instruction.
    uint16_t step(void);

    // Get clock
    uint64_t Clock(void) const noexcept {
        return tackt_.load(std::memory_order_relaxed);
    }
    uint8_t T_States() const noexcept;

    // Get count of performed instructions since last reset.
    uint64_t Instructions(void) const noexcept {
        return ccount_.load(std::memory_order_relaxed);
    }

    // return current simulation type.
    cputype_t isType() const {
        return cputype_;
    }

    // set simulation type.
    void setType(cputype_t to) {
        cputype_ = to;
    }

    // get running state.
    // true if z80 thread is running.
    bool isRunning(void) const noexcept {
        return cpuid_ && !terminated_.load(std::memory_order_acquire);
    }

    void busrequest(bool req);

    // stop/start cpu thread.
    // returns true if thread was NOT already running.
    bool setPower(bool to);

    // join to running thread if one.
    int join() {
        if (isRunning() && cpuid_->joinable())
            cpuid_->join();
        return -1;
    }

    // Some defines to make the implementation easier to read.

    /*
     * Enumeration to access lower and higher part of a word register.
     * Z80/8080 using little endian. Swap it if your hosts doesn't use le too.
     */
    enum { LSB, MSB };

    /*
     * All internal Registers of the Z80/8080 are implemented by this union
     */
    typedef union {
        uint16_t w;
        uint8_t b[2];
    } reg_t;

    typedef enum { /* interrupt mode of CPU */
                   IM0,
                   IM1,
                   IM2
    } int_mode_t;

    // flag register masks.
    enum {
        SHIFT_C = 0,
        SHIFT_N = 1,
        SHIFT_P = 2,
        SHIFT_X = 3,
        SHIFT_H = 4,
        SHIFT_Y = 5,
        SHIFT_Z = 6,
        SHIFT_S = 7
    };
    typedef enum {
        FLAG_C = (1 << SHIFT_C),
        FLAG_N = (1 << SHIFT_N),
        FLAG_P = (1 << SHIFT_P),
        FLAG_X = (1 << SHIFT_X),
        FLAG_H = (1 << SHIFT_H),
        FLAG_Y = (1 << SHIFT_Y),
        FLAG_Z = (1 << SHIFT_Z),
        FLAG_S = (1 << SHIFT_S)
    } flag_e;

    // Read Register and internal States
    uint8_t A() const {
        return regAF_[curaf_].b[MSB];
    }
    uint8_t F() const {
        return regAF_[curaf_].b[LSB];
    }
    uint16_t AF() const {
        return regAF_[curaf_].w;
    }

    uint8_t B() const {
        return regBC_[currp_].b[MSB];
    }
    uint8_t C() const {
        return regBC_[currp_].b[LSB];
    }
    uint16_t BC() const {
        return regBC_[currp_].w;
    }

    uint8_t D() const {
        return regDE_[currp_].b[MSB];
    }
    uint8_t E() const {
        return regDE_[currp_].b[LSB];
    }
    uint16_t DE() const {
        return regDE_[currp_].w;
    }

    uint8_t H() const {
        return regHL_[currp_].b[MSB];
    }
    uint8_t L() const {
        return regHL_[currp_].b[LSB];
    }
    uint16_t HL() const {
        return regHL_[currp_].w;
    }

    uint16_t AF_() const {
        return regAF_[1 - curaf_].w;
    }
    uint16_t BC_() const {
        return regBC_[1 - currp_].w;
    }
    uint16_t DE_() const {
        return regDE_[1 - currp_].w;
    }
    uint16_t HL_() const {
        return regHL_[1 - currp_].w;
    }

    uint8_t XH() const {
        return regIX_.b[MSB];
    }
    uint8_t XL() const {
        return regIX_.b[LSB];
    }
    uint16_t IX() const {
        return regIX_.w;
    }

    uint8_t YH() const {
        return regIY_.b[MSB];
    }
    uint8_t YL() const {
        return regIY_.b[LSB];
    }
    uint16_t IY() const {
        return regIY_.w;
    }

    uint8_t MH() const {
        return regpM_->b[MSB];
    }
    uint8_t ML() const {
        return regpM_->b[LSB];
    }
    uint16_t M() const {
        return regpM_->w;
    }

    uint8_t I() const {
        return regIR_.b[MSB];
    }
    uint8_t R() const {
        return regIR_.b[LSB];
    }
    uint16_t IR() const {
        return regIR_.w;
    }

    uint16_t PC() const {
        return regPC_.w;
    }
    uint16_t SP() const {
        return regSP_.w;
    }

    int_mode_t IM() const {
        return regIM_;
    }
    uint8_t IFF() const {
        return IFF1_ | (IFF2_ << 1);
    }

    uint8_t tstates(uint16_t pc);

    // Measured effective emulation speed.
    double mhz() const noexcept;

    // Limit the continuously running CPU to the requested clock frequency.
    // A value of 0.0 disables the limit. Positive values below 0.000001
    // MHz, negative values, NaN and infinity are rejected and leave the
    // current limit unchanged.
    bool setMHz(double mhz) noexcept;

    // Configured speed limit, or 0.0 when running without a limit.
    double targetMHz() const noexcept {
        return target_mhz_.load(std::memory_order_relaxed);
    }

    uint64_t instsec() const noexcept;

	bool trace(bool set){
		bool old = trace_;
		trace_=set;
		return old;
	}

  protected:
    unsigned curaf_; // Selected AF register
    unsigned currp_; // Selected 2nd register set

    reg_t regAF_[2]; // AF Register set
    reg_t regBC_[2]; // BC Register set
    reg_t regDE_[2]; // DE Register set
    reg_t regHL_[2]; // HL Register set
    reg_t regIX_;    // IX Register
    reg_t regIY_;    // IY Register
    reg_t regPC_;    // Program counter
    reg_t regSP_;    // Stack pointer
    reg_t regIR_;    // Interrupt vector and refresh counter.

  private:
    static const char* const version_;
    static const char* const copyright_;
    // instruction decoders
    uint16_t Decode(void);
    uint16_t Decode(uint16_t pc);
    uint16_t DecodeCB(uint16_t pc);
    uint16_t DecodeED(uint16_t pc);
    uint16_t DecodeXXCB(uint16_t pc);

    // Calculate both timing paths in one opcode scan. The low byte is the
    // normal/not-taken timing, the high byte the alternate/taken timing.
    uint16_t instructionTStatesPair(uint16_t pc) const;

    // Calculate instruction timing without relying on memory after execution.
    uint8_t instructionTStates(uint16_t pc, bool condition) const;

    // Determine the timing path selected by the current registers, flags and
    // memory. Used by the trace disassembler before executing the instruction.
    bool instructionUsesAlternateTiming(uint16_t pc) const;

    // bus interface wrapper.
    uint16_t setBus(void);

    // bus access helper functions
    uint8_t m1(uint16_t addr);               // normal opcode fetch
    uint8_t im1iack(uint16_t addr);          // interrupt ACK opcode fetch
    uint8_t rd(uint16_t addr);               // Read Interface to Memory
    void wr(uint16_t addr, uint8_t b);       // Write Interface to Memory
    uint8_t io_in(uint16_t adr);             // Interface for port input
    void io_out(uint16_t adr, uint8_t data); // Interface for port output
    void dorefresh(void);                    // refresh cycle

    void doreset(void); // init to reset state

    /**
     * \union opc
     * \brief Upon establishing the opcode,
     * the Z80's path of action is generally dictated by these values:
     */
    typedef union opc {
        opc(uint8_t n = 0x76) : b(n) {}
        uint8_t b;
        struct {
            uint8_t z : 3, //! \var z = the opcode's 3rd octal digit (i.e. bits 2-0)
                y : 3,     //! \var y = the opcode's 2nd octal digit (i.e. bits 5-3)
                x : 2;     //! \var the opcode's 1st octal digit (i.e. bits 7-6)
        };
        struct {
            uint8_t _ : 3,
                q : 1, //! \var y rightshifted one position (i.e. bits 5-4)
                p : 2; //! \var y modulo 2 (i.e. bit 3)
        };
    } opc_t;

    // Disassembler functions.

    static const char* const dis_TableCC[8];
    static const char* const dis_Alutable[8];
    static const char* const dis_Rottable[8];
    static const char* const dis_BlkTable[4][4];

    typedef string (Z80::*dis_decf)(opc_t opc, uint16_t& pc) const;
    static const dis_decf dis_BaseX[4];
    static const dis_decf dis_BaseCBX[4];
    static const dis_decf dis_BaseX0Z[8];
    static const dis_decf dis_BaseX3Z[8];

    string dis_nn(uint16_t& pc) const;
    string dis_n(uint16_t& pc) const;
    string dis_dsp(uint16_t& pc) const;
    string dis_d(uint16_t& pc) const;
    string dis_alu_Opr(opc_t opc, uint16_t& pc) const;
    string dis_rot_Opr(opc_t opc, uint16_t& pc) const;
    string dis_BaseEDX1Z(opc_t opc, uint16_t& pc) const;
    string dis_rp(int n) const;
    string dis_rp2(int n) const;
    string dis_r(uint8_t n, uint16_t& pc) const;

    string dis_DecodeDD(uint16_t& pc) const;
    string dis_DecodeFD(uint16_t& pc) const;
    string dis_DecodeCB(uint16_t& pc) const;
    string dis_DecodeED(uint16_t& pc) const;
    string dis_Decode(uint16_t& pc) const;
    string dis_DecodeBaseX0(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX1(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX2(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX3(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX0Z0(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX0Z1(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX0Z2(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX0Z3(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX0Z4(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX0Z5(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX0Z6(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX0Z7(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX3Z0(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX3Z1(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX3Z2(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX3Z3(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX3Z4(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX3Z5(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX3Z6(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseX3Z7(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseCBX0(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseCBX1(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseCBX2(opc_t opc, uint16_t& pc) const;
    string dis_DecodeBaseCBX3(opc_t opc, uint16_t& pc) const;

    // read signed offset =displacement
    int16_t dis(uint16_t pc) {
        return (int8_t)rd(pc);
    }
    bool trace_;
    // read word from memory
    uint16_t nn(uint16_t pc);

    // write word to memory
    void nn(uint16_t pc, uint16_t data);

    // called on invalid opcodes
    virtual uint16_t noni(const opc_t& opc, uint16_t pc) {
        // clog << "noni(" << hex << setfill('0') << setw(2) << opc.b << ", " <<
        // setw(4) << pc << ')';
        return regPC_.w + 1;
    }

    // flag manipulation functions
    void setf(flag_e f, bool to); // set flag to 'to'
    void setf(flag_e f);          // set flag true
    void clrf(flag_e f);          // set flag false
    uint8_t chkf(flag_e f) const; // chak flag 0=false
    void invf(flag_e f);          // toggle flag

    // parity lookup function
    uint8_t parity(uint8_t of) const;

    // conditional test function table
    bool condition_;
    typedef bool (Z80::*cc)(void) const;
    bool cc_NZ(void) const;
    bool cc_Z(void) const;
    bool cc_NC(void) const;
    bool cc_C(void) const;
    bool cc_PO(void) const;
    bool cc_PE(void) const;
    bool cc_P(void) const;
    bool cc_N(void) const;
    static const cc TableCC[8];
    bool testCondition(uint8_t conditionCode) const noexcept;

    // get register and register pair reference
    uint16_t& rp(int n);
    uint16_t& rp2(int n);
    uint8_t& r(uint8_t n, uint16_t& pc);

    // write to register or indirect indiziert r,(hl|ix+d|iy+d)
    void r(uint8_t n, uint8_t d, uint16_t& pc);

    // decoder tables
    typedef uint16_t (Z80::*decf)(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseCBX0(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseCBX1(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseCBX2(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseCBX3(opc_t opc, uint16_t pc);
    static const decf BaseCBX[4];

    uint16_t DecodeBaseX0(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX1(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX2(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX3(opc_t opc, uint16_t pc);
    static const decf BaseX[4];

    uint16_t DecodeBaseX0Z0(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX0Z1(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX0Z2(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX0Z3(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX0Z4(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX0Z5(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX0Z6(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX0Z7(opc_t opc, uint16_t pc);
    static const decf BaseX0Z[8];

    uint16_t DecodeBaseX3Z0(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX3Z1(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX3Z2(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX3Z3(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX3Z4(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX3Z5(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX3Z6(opc_t opc, uint16_t pc);
    uint16_t DecodeBaseX3Z7(opc_t opc, uint16_t pc);
    static const decf BaseX3Z[8];

    uint16_t BaseEDX1Z(opc_t opc, uint16_t pc);

    // Arithmetics and logic based function table
    uint16_t alu_ADD(opc_t opc, uint16_t pc);
    uint16_t alu_ADC(opc_t opc, uint16_t pc);
    uint16_t alu_SUB(opc_t opc, uint16_t pc);
    uint16_t alu_SBC(opc_t opc, uint16_t pc);
    uint16_t alu_AND(opc_t opc, uint16_t pc);
    uint16_t alu_XOR(opc_t opc, uint16_t pc);
    uint16_t alu_OR(opc_t opc, uint16_t pc);
    uint16_t alu_CP(opc_t opc, uint16_t pc);
    static const decf Alutable[8];

    // Shift and rotation based function table
    uint16_t rot_RLC(opc_t opc, uint16_t pc);
    uint16_t rot_RRC(opc_t opc, uint16_t pc);
    uint16_t rot_RL(opc_t opc, uint16_t pc);
    uint16_t rot_RR(opc_t opc, uint16_t pc);
    uint16_t rot_SLA(opc_t opc, uint16_t pc);
    uint16_t rot_SRA(opc_t opc, uint16_t pc);
    uint16_t rot_SLL(opc_t opc, uint16_t pc);
    uint16_t rot_SRL(opc_t opc, uint16_t pc);
    static const decf Rottable[8];

    // Auto and Autorepeat function table
    uint16_t blk_LDI(opc_t opc, uint16_t pc);
    uint16_t blk_CPI(opc_t opc, uint16_t pc);
    uint16_t blk_INI(opc_t opc, uint16_t pc);
    uint16_t blk_OUTI(opc_t opc, uint16_t pc);
    uint16_t blk_LDD(opc_t opc, uint16_t pc);
    uint16_t blk_CPD(opc_t opc, uint16_t pc);
    uint16_t blk_IND(opc_t opc, uint16_t pc);
    uint16_t blk_OUTD(opc_t opc, uint16_t pc);
    uint16_t blk_LDIR(opc_t opc, uint16_t pc);
    uint16_t blk_CPIR(opc_t opc, uint16_t pc);
    uint16_t blk_INIR(opc_t opc, uint16_t pc);
    uint16_t blk_OUTIR(opc_t opc, uint16_t pc);
    uint16_t blk_LDDR(opc_t opc, uint16_t pc);
    uint16_t blk_CPDR(opc_t opc, uint16_t pc);
    uint16_t blk_INDR(opc_t opc, uint16_t pc);
    uint16_t blk_OUTDR(opc_t opc, uint16_t pc);
    static const decf BlkTable[4][4];

    // parety lookup table
    static const uint8_t partab_[32];
    static const uint8_t tackttbl_[4][256][4];

    reg_t* regpM_; // Not Peter Moosleitner it's the current HL/IX/IY selection

    Z80Bus bus_; // The current CPU Bus state.

    std::atomic<uint64_t> ccount_; // instruction counter
    std::atomic<uint64_t> instsec_;
    std::atomic<uint64_t> tackt_; // T-state counter
    std::atomic<uint8_t> tstates_;
    std::atomic<double> mhz_;
    std::atomic<double> target_mhz_;
    std::atomic<uint64_t> measurement_epoch_;
    std::atomic<uint64_t> pacing_epoch_;
    cputype_t cputype_; // cpu simulation mode
    uint8_t IFF1_ : 1,  // Internal interrupt flip-flops
        IFF2_ : 1,
        IFFEI_ : 1, // Flag last opcode was EI
        NMIF_ : 1;  // NMI Flank detection

    int_mode_t regIM_; // Current interrupt mode

    // the interface to the cpu environment.
    virtual uint16_t bus(Z80Bus& iobus) = 0;

    bool busy_;
    int16_t displacement_; // ix/iy offset (byte 3 of opcode)

    // cpu thread controll
    void cputhread();
    std::thread* cpuid_; // cpu thread id.
    void mhzthread();
    std::atomic_bool mhzflg_;
    std::thread* mhzid_; // mhz thread id.
    std::atomic_bool terminated_;
    std::mutex pacing_mutex_;
    std::condition_variable pacing_cv_;
};

/*
 * Here is a template to inheritance from this simulator
#include "Z80.h"

// Your system ram may be only one blob.
static uint8_t ram[0x10000];

// And ports may be also only storage locations
static uint8_t port[0x100];

// And now declare your own cpu class inheritances from the Z80 class

class MyZ80:public Z80
{
public:
  MyZ80 (cputype_t type)
  :Z80(type)
  {};

  ~MyZ80 (){};

  // You need to implement the pure virtual bus interface function
  uint16_t bus(Z80Bus_t &iobus);

  // And if you have compiled including the disassembler then also
  uint8_t rmem(uint16_t addr) const;
};

uint8_t MyZ80::rmem(uint16_t addr) const
{
    return ram[addr];
}

uint16_t MyZ80::bus(Z80Bus &iobus)
{
   // M1 opcode fetch cycle
    if ( iobus.check(RD|M1|MEMREQ))
        iobus = (Z80Bus::data_t) RAM((Z80Bus::address_t) iobus);

    // interrupt ack opcode fetch cycle
    else if (iobus.check(RD|MEMREQ))
        iobus = (Z80Bus::data_t) RAM((Z80Bus::address_t) iobus);

    // Mem read cycle
    else if (iobus.check(WR|MEMREQ))
        iobus = (Z80Bus::data_t) RAM((Z80Bus::address_t) iobus);

    // Mem write cycle
    else if (iobus.check(RD|IOREQ|M1))
        RAM((Z80Bus::address_t)iobus) = (Z80Bus::data_t)iobus;

    // input operation
    else if (iobus.check(IOREQ|RD))
        iobus = (Z80Bus::data_t) Input((Z80Bus::address_t) iobus);

    // output operation
    else if (iobus.check(IOREQ|WR))
        Output((Z80Bus::address_t)iobus,(Z80Bus::data_t) iobus);

    // refresh cycle.
    else if (iobus.check(MEMREQ|REFRESH))
        dorefresh();
    return 0;
}

*/

#endif /* Z80DECODER_H_ */
