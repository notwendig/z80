/* Copyright (C) 2014  Juergen Willi Sievers @notwendiger.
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
 */

#include "Z80.h"

#include <sstream>
#include <iomanip>
#include <assert.h>


const char * const dis_label_[2] = { "-AF- --Flag-- -BC- -DE- -HL- -IX- -IY- -IR- -SP- -AF- -BC- -DE- -HL- IF IM -PC-: M1 .. .. .. .. : Mnemonics",
									  "-AF- --Flag-- -BC- -DE- -HL- -IR- -SP- -PC-: .. .. .. : Mnemonics"};

static const Z80::reg_t *dis_pM=0;

string Z80::dis_dsp(uint16_t& pc)  const
{
	static stringstream dis;

	if(dis_pM == &regHL_[currp_])
		return string("");

	if((pc -regPC_.w) == 2)
	{
		dis.str("");
		dis << dec << showpos << (int)(int8_t) rmem(pc++);
	}
	return dis.str();
}

/*
 * Helper function prints one word (2byte)
 */
string Z80::dis_n(uint16_t &pc)  const
{
	ostringstream s;
	s << hex << setfill('0') << setw(2) << (uint16_t) rmem(pc++);
	return s.str();
}

/*
 * Helper function prints one word (2byte)
 */
string Z80::dis_nn(uint16_t &pc) const
{
	ostringstream s;
	s << hex << setfill('0') << setw(4)
			<< (uint16_t) (rmem(pc) | (rmem(pc+1)) << 8);
	pc +=2;
	return s.str();
}

/*
 *  helper function reads one signed byte
 */
string Z80::dis_d(uint16_t &pc) const
{
	ostringstream s;
	int tmp = (int8_t) rmem(pc++);
	s << hex << setfill('0') << setw(4) << (uint16_t)((int16_t)pc+tmp);
	return s.str();
}

/*
 * Check-Function Dispatcher-Table to call test function by index.
 */
const char * const Z80::dis_TableCC[8] =
{ "NZ", "Z", "NC", "C", "PO", "PE", "P", "N" };

/*
 * Arithmetic-Function Dispatcher-Table to call arithmetic function by index.
 */
const char * const Z80::dis_Alutable[8] =
{ "ADD", "ADC", "SUB", "SBC", "AND", "XOR", "OR", "CP" };

/*
 * Rotate and shift functions
 */

// RLC	RRC	RL	RR	SLA	SRA	SLL	SRL
const char * const Z80::dis_Rottable[8] =
{ "RLC", "RRC", "RL", "RR", "SLA", "SRA", "SLL", "SRL" };

const char * const Z80::dis_BlkTable[4][4] =
{
{
	"LDI", "CPI", "INI", "OUTI" },
{
	"LDD", "CPD", "IND", "OUTD" },
{
	"LDIR", "CPIR", "INIR", "OTIR" },
{
	"LDDR", "CPDR", "INDR", "OTDR" }
};

string Z80::dis_BaseEDX1Z(opc_t opc, uint16_t& pc) const
{
	ostringstream s;

	switch (opc.z)
	{
	case 0:
		if (opc.y == 6)   // OPC: IN (C)
		{
			s << "IN (C)";
		}
		else
		{		// OPC: IN r[y], (C)
			s << "IN " << dis_r(opc.y, pc) << ", (C)";
		}
		break;
	case 1:
		if (opc.y == 6)    // OPC: OUT (C)
		{
			s << "OUT (C)";
		}
		else
		{		// OPC: OUT (C), r[y]
			s << "OUT (C), " << dis_r(opc.y, pc);
		}
		break;
	case 2:
		if (opc.q)    // OPC: ADC HL, rp[p]
		{
			s << "ADC HL, " << dis_rp(opc.p);
		}
		else
		{    // OPC: SBC HL, rp[p]
			s << "SBC HL, " << dis_rp(opc.p);
		}
		break;
	case 3:
		if (!opc.q)    // OPC: LD (nn), rp[p]
		{
			s << "LD (" << dis_nn(pc) << "), " << dis_rp(opc.p);
		}
		else
		{    // OPC: LD rp[p], (nn)
			s << "LD " << dis_rp(opc.p) << ", (" << dis_nn(pc) << ")";
		}
		pc += 2;
		break;

	case 4:			// OPC: NEG
	{
		s << "NEG";
	}
		break;
	case 5:    // RETN RETI
		if (opc.y == 1)
			s << "RETI";
		else
			s << "RETN";
		break;
	case 6:    // OPC: IM im[y]
	{
		static const char * const im = "00120012";
		s << "IM" << im[opc.y];
	}
		break;
	case 7:
		switch (opc.y)
		{
		case 0:	// OPC: LD I, A
			s << "LD I, A";
			break;
		case 1:	// OPC: LD R, A
			s << "LD R, A";
			break;
		case 2:	// OPC: LD A, I
			s << "LD A, I";
			break;
		case 3:	// OPC: LD A, R
			s << "LD A, R";
			break;
		case 4:	// OPC: RRD
			s << "RRD";
			break;
		case 5:		// OPC: RLD
			s << "RLD";
			break;
		case 6:	// OPC:	NONI
		case 7:	// OPC: NONI
			s << "DB " << hex << setfill('0') << (unsigned) (opc.b);
			break;
		}
		break;
	}
	return s.str();
}

string Z80::dis_rp(int n) const
{
	stringstream s;
	switch (n)
	{
	case 0:
		s << "BC";
		break;
	case 1:
		s << "DE";
		break;
	case 2:
		if (dis_pM == &regHL_[currp_])
			s << "HL";
		else if (dis_pM == &regIX_)
			s << "IX";
		else
			s << "IY";
		break;
	case 3:
		s << "SP";
		break;
	}
	return s.str();
}

string Z80::dis_rp2(int n) const
{
	stringstream s;
	if (n != 3)
		return dis_rp(n);
	s << "AF";
	return s.str();
}

// B, C, D, E, H, L, (HL)|(IX+d)|(IY+d), A
string Z80::dis_r(uint8_t n, uint16_t &pc) const
{
	stringstream s;
	switch (n)
	{
	case 0:
		s << "B";
		break;
	case 1:
		s << "C";
		break;
	case 2:
		s << "D";
		break;
	case 3:
		s << "E";
		break;
	case 4:
		s	<< (char*) (dis_pM == &regHL_[currp_] ?	"H" : (dis_pM == &regIX_ ? "XH" : "YH"));
		break;
	case 5:
		s	<< (char*) (dis_pM == &regHL_[currp_] ?	"L" : (dis_pM == &regIX_ ? "XL" : "YL"));
		break;
	case 6:
		if (dis_pM == &regHL_[currp_])
			s << "(" << dis_rp(2) << ")";
		else
		{
			s << "(I" << (char) (dis_pM == &regIX_ ? 'X' : 'Y') << dis_dsp(pc) << ")";
		}
		break;
	case 7:
		s << "A";
		break;
	}
	return s.str();
}

string Z80::dis_DecodeDD(uint16_t &pc) const
{
	stringstream s;
	dis_pM = &regIX_;
	opc_t opc = rmem(pc);
	if (opc.b != 0xDD && opc.b != 0xFD && opc.b != 0xED)
		s << (this->*dis_BaseX[opc.x])(opc, ++pc);
	else
		s << "DB DDh ; WARNING: prefix";
	return s.str();
}

string Z80::dis_DecodeFD(uint16_t& pc) const
{
	stringstream s;
	dis_pM = &regIY_;
	opc_t opc = rmem(pc);
	if (opc.b != 0xDD && opc.b != 0xFD && opc.b != 0xED)
		s << (this->*dis_BaseX[opc.x])(opc, ++pc);
	else
		s << "DB FDh ; WARNING: prefix";
	return s.str();
}

string Z80::dis_DecodeCB(uint16_t& pc) const
{
	if (dis_pM != &regHL_[currp_])
	{
		dis_dsp(pc);
	}
	opc_t opc = rmem(pc++);

	return (this->*dis_BaseCBX[opc.x])(opc, pc);
}

string Z80::dis_DecodeED(uint16_t& pc) const
{
	stringstream s;
	opc_t opc = rmem(pc);
	switch (opc.x)
	{
	case 1:
		s << dis_BaseEDX1Z(opc, ++pc);
		break;
	case 2:
		if (opc.z <= 3 && opc.y >= 4)
		{
			pc++;
			s << dis_BlkTable[opc.y & 3][opc.z];
			break;
		}
		// NO BREAK
	case 0:
	case 3:
	default:
		s << "DB EDh ; WARNING: prefix";
		break;
	}
	return s.str();
}

string Z80::dis_Decode(uint16_t &pc) const
{
	dis_pM = &regHL_[currp_];

	opc_t opc = rmem(pc++);
	return (this->*dis_BaseX[opc.x])(opc, pc);
}

string Z80::dis_DecodeBaseX0(opc_t opc, uint16_t& pc) const
{
	return (this->*dis_BaseX0Z[opc.z])(opc, pc);
}

string Z80::dis_DecodeBaseX1(opc_t opc, uint16_t& pc) const
{
	stringstream s;
	if (opc.y == 6 && opc.z == 6)    // OPC: HALT
	{
		s << "HALT";
	}
	else				// LD r[y], r[z]
	{
		const reg_t *tmp = dis_pM;
		dis_pM = ( dis_pM != &regHL_[currp_] && opc.z == 6) ? &regHL_[currp_] : dis_pM;
		s << "LD " << dis_r(opc.y, pc);
		dis_pM = tmp;
		s << ", " << dis_r(opc.z, pc);
	}
	return s.str();
}

string Z80::dis_DecodeBaseX2(opc_t opc, uint16_t& pc) const
{
	// OPC: alu[y] r[z]
	stringstream s;
	s << dis_Alutable[opc.y] << ' ' << dis_r(opc.z, pc);
	return s.str();
}

string Z80::dis_DecodeBaseX3(opc_t opc, uint16_t& pc) const
{
	return (this->*dis_BaseX3Z[opc.z])(opc, pc);
}

const Z80::dis_decf Z80::dis_BaseX[4] =
{
	&Z80::dis_DecodeBaseX0, &Z80::dis_DecodeBaseX1,
	&Z80::dis_DecodeBaseX2, &Z80::dis_DecodeBaseX3
};

string Z80::dis_DecodeBaseX0Z0(opc_t opc, uint16_t& pc) const
{
	stringstream s;
	switch (opc.y)
	{
	case 0:			//      OPC: NOP
		s << "NOP";
		break;
	case 1:			// OPC: EX AF, AF'
		s << "EX AF,AF'";
		break;
	case 2:			// OPC: DJNZ d
		s << "DJNZ " << dis_d(pc);
		break;
	case 3:			// OPC: JR d
		s << "JR " << dis_d(pc);
		break;
	case 4: // OPC: JR cc[y-4], d
	case 5:
	case 6:
	case 7:
		s << "JR " << dis_TableCC[opc.y - 4] << ", " << dis_d(pc);
		break;
	default:
		throw "Internal";
	}
	return s.str();
}

string Z80::dis_DecodeBaseX0Z1(opc_t opc, uint16_t& pc) const
{
	stringstream s;
	if (opc.q)
	{
		// OPC: ADD HL, rp[p]
		s << "ADD " << dis_rp(2) << ", " << dis_rp(opc.p);
	}
	else
	{
		// OPC: LD rp[p], nn
		s << "LD " << dis_rp(opc.p) << ", " << dis_nn(pc);
	}
	return s.str();
}

string Z80::dis_DecodeBaseX0Z2(opc_t opc, uint16_t& pc) const
{
	stringstream s;
	switch (opc.p)
	{
	case 0:
		if (opc.q)		// OPC: LD A, (BC)
		{
			s << "LD A, (BC)";
		}
		else			// OPC: LD (BC), A
		{
			s << "LD (BC), A";
		}
		break;
	case 1:
		if (opc.q)		// OPC: LD A, (DE)
		{
			s << "LD A, (DE)";
		}
		else			// OPC: LD (DE), A
		{
			s << "LD (DE), A";
		}
		break;
	case 2:
		if (opc.q)		// OPC: LD HL, (nn)
		{
			s << "LD " << dis_rp(2) << ", (" << dis_nn(pc) << ")";
		}
		else			// OPC: LD (nn), HL
		{
			s << "LD (" << dis_nn(pc) << "), " << dis_rp(2);
		}
		break;
	case 3:
		if (opc.q)		// OPC: LD A, (nn)
		{
			s << "LD A, (" << dis_nn(pc) << ")";
		}
		else			// OPC: LD (nn), A
		{
			s << "LD (" << dis_nn(pc) << "), A";
		}
		break;
	}
	return s.str();
}

string Z80::dis_DecodeBaseX0Z3(opc_t opc, uint16_t& pc) const
{
	stringstream s;
	if (opc.q)			// OPC: DEC rp[p]
	{
		s << "DEC " << dis_rp(opc.p);
	}
	else				// OPC: INC rp[p]
	{
		s << "INC " << dis_rp(opc.p);
	}
	return s.str();
}

string Z80::dis_DecodeBaseX0Z4(opc_t opc, uint16_t& pc) const
{
	// OPC: INC r[y]
	stringstream s;
	s << "INC " << dis_r(opc.y, pc);
	return s.str();
}

string Z80::dis_DecodeBaseX0Z5(opc_t opc, uint16_t& pc) const
{
	// OPC: DEC r[y]
	stringstream s;
	s << "DEC " << dis_r(opc.y, pc);
	return s.str();
}

string Z80::dis_DecodeBaseX0Z6(opc_t opc, uint16_t& pc) const
{
	// OPC: LD r[y], n
	stringstream s;
	s << "LD " << dis_r(opc.y, pc) << ", " << dis_n(pc);
	return s.str();
}

string Z80::dis_DecodeBaseX0Z7(opc_t opc, uint16_t& pc) const
{
	stringstream s;
	switch (opc.y)
	{
	case 0:			//      RLCA
		s << "RLCA";
		break;
	case 1:			//      RRCA
		s << "RRCA";
		break;
	case 2:			//       RLA
		s << "RLA";
		break;
	case 3:			//       RRA
		s << "RRA";
		break;
	case 4:			//       DAA
		s << "DAA";
		break;
	case 5:			//      CPL
		s << "CPL";
		break;
	case 6:			//       SCF
		s << "SCF";
		break;
	case 7:			//       CCF
		s << "CCF";
		break;
	}
	return s.str();
}

const Z80::dis_decf Z80::dis_BaseX0Z[8] =
{
	&Z80::dis_DecodeBaseX0Z0, &Z80::dis_DecodeBaseX0Z1,
	&Z80::dis_DecodeBaseX0Z2, &Z80::dis_DecodeBaseX0Z3,
	&Z80::dis_DecodeBaseX0Z4, &Z80::dis_DecodeBaseX0Z5,
	&Z80::dis_DecodeBaseX0Z6, &Z80::dis_DecodeBaseX0Z7
};

string Z80::dis_DecodeBaseX3Z0(opc_t opc, uint16_t& pc) const
{
	// OPC: RET cc[y]
	stringstream s;
	s << "RET " << dis_TableCC[opc.y];
	return s.str();
}

string Z80::dis_DecodeBaseX3Z1(opc_t opc, uint16_t& pc) const
{
	stringstream s;
	if (!opc.q)
	{				// OPC: POP rp2[p]
		s << "POP " << dis_rp2(opc.p);
	}
	else
	{
		switch (opc.p)
		{
		case 0:		// OPC: RET
			s << "RET";
			break;
		case 1:		// OPC: EXX
			s << "EXX";
			break;
		case 2:		// OPC: JP HL
			s << "JP " << dis_rp(2);
			break;
		case 3:		// OPC: LD SP, HL
			s << "LD SP, " << dis_rp(2);
			break;
		}
	}
	return s.str();
}

string Z80::dis_DecodeBaseX3Z2(opc_t opc, uint16_t& pc) const
{
	// OPC: JP cc[y], nn
	stringstream s;
	if(cputype_ == Zilog80)
		s << "JP " << dis_TableCC[opc.y] << ", " << dis_nn(pc);
	else
		s << 'J' << dis_TableCC[opc.y] << ' ' << dis_nn(pc);
	return s.str();
}

string Z80::dis_DecodeBaseX3Z3(opc_t opc, uint16_t& pc) const
{
	stringstream s;
	switch (opc.y)
	{
	case 0:			// OPC: JP nn
		s << "JP " << dis_nn(pc);
		break;
	case 1:			// OPC: (CB prefix)
		s << dis_DecodeCB(pc);
		break;
	case 2:			// OPC: OUT (n), A
		s << "OUT (" << dis_n(pc) << "), A";
		break;
	case 3:			// OPC: IN A, (n)
		s << "IN A, " << dis_n(pc);
		break;
	case 4:			// OPC: EX (SP), HL
			if( cputype_ == Zilog80 )
				s << "EX (SP), " << dis_rp(2);
			else
				s << "XTHL";
		break;
	case 5:			// OPC: EX DE, HL
		s << (char*) ( cputype_ == Zilog80 ? "EX DE, HL" : "XCHG");
		break;
	case 6:			// OPC: DI
		s << "DI";
		break;
	case 7:			// OPC: EI
		s << "EI";
		break;
	}
	return s.str();
}

string Z80::dis_DecodeBaseX3Z4(opc_t opc, uint16_t& pc) const
{
	// OPC: CALL cc[y], nn
	stringstream s;
	s << "CALL " << dis_TableCC[opc.y] << ", " << dis_nn(pc);
	return s.str();
}

string Z80::dis_DecodeBaseX3Z5(opc_t opc, uint16_t& pc) const
{
	stringstream s;
	if (!opc.q)			// OPC: PUSH rp2[p]
	{
		s << "PUSH " << dis_rp2(opc.p);
	}
	else
	{
		switch (opc.p)
		{
		case 0:		// OPC: CALL nn
			s << "CALL " << dis_nn(pc);
			break;
		case 1:		// OPC: (DD prefix)
			s << dis_DecodeDD(pc);
			break;
		case 2:		// OPC: (ED prefix)
			s << dis_DecodeED(pc);
			break;
		case 3:		// OPC: (FD prefix)
			s << dis_DecodeFD(pc);
			break;
		}
	}
	return s.str();
}

string Z80::dis_DecodeBaseX3Z6(opc_t opc, uint16_t& pc) const
{
	// OPC: alu[y] n
	stringstream s;
	s << dis_Alutable[opc.y] << ' ' << dis_n(pc);
	return s.str();
}

string Z80::dis_DecodeBaseX3Z7(opc_t opc, uint16_t& pc) const
{
	// OPC: RST y*8
	stringstream s;
	s << "RST " << hex << setfill('0') << setw(2) << (unsigned) (opc.y * 8);
	return s.str();
}

const Z80::dis_decf Z80::dis_BaseX3Z[8] =
{
	&Z80::dis_DecodeBaseX3Z0, &Z80::dis_DecodeBaseX3Z1,
	&Z80::dis_DecodeBaseX3Z2, &Z80::dis_DecodeBaseX3Z3,
	&Z80::dis_DecodeBaseX3Z4, &Z80::dis_DecodeBaseX3Z5,
	&Z80::dis_DecodeBaseX3Z6, &Z80::dis_DecodeBaseX3Z7
};

string Z80::dis_DecodeBaseCBX0(opc_t opc, uint16_t& pc) const
{
	// OPC: rot[y] r[z]
	stringstream s;
	s << dis_Rottable[opc.y] << ' ' ;

	if (dis_pM != &regHL_[currp_])
		s << dis_r(6, pc);
	else
		s << dis_r(opc.z, pc);

	if (dis_pM != &regHL_[currp_] && opc.z != 6)
	{
		dis_pM = &regHL_[currp_];
		s << ", " << dis_r(opc.z, pc);
	}
	return s.str();
}

string Z80::dis_DecodeBaseCBX1(opc_t opc, uint16_t& pc) const
{
	// OPC: BIT y, r[z]
	stringstream s;
	s << "BIT " << dec << (int)opc.y << ", ";
	if (dis_pM != &regHL_[currp_])
		s << dis_r(6, pc);
	else
		s << dis_r(opc.z, pc);
	return s.str();
}

string Z80::dis_DecodeBaseCBX2(opc_t opc, uint16_t& pc) const
{
	// OPC: 	RES y, r[z]
	stringstream s;
	s << "RES " << dec << (int)opc.y << ", ";
	if (dis_pM != &regHL_[currp_])
		s << dis_r(6, pc);
	else
		s << dis_r(opc.z, pc);

	if (dis_pM != &regHL_[currp_] && opc.z != 6)
	{
		dis_pM = &regHL_[currp_];
		s << ", " << dis_r(opc.z, pc);
	}
	return s.str();
}

string Z80::dis_DecodeBaseCBX3(opc_t opc, uint16_t& pc) const
{
	// OPC: SET y, r[z]
	stringstream s;
	s << "SET " << dec << (int)opc.y << ", ";
	if (dis_pM != &regHL_[currp_])
		s << dis_r(6, pc);
	else
		s << dis_r(opc.z, pc);

	if (dis_pM != &regHL_[currp_] && opc.z != 6)
	{
		dis_pM = &regHL_[currp_];
		s << ", " << dis_r(opc.z, pc);
	}
	return s.str();
}

const Z80::dis_decf Z80::dis_BaseCBX[4] =
{
	&Z80::dis_DecodeBaseCBX0, &Z80::dis_DecodeBaseCBX1,
	&Z80::dis_DecodeBaseCBX2, &Z80::dis_DecodeBaseCBX3
};

static const char *flags(uint8_t n)
{
	static const char fc[] = "SZYHXPNC";
	static char fres[9];
	int i;
	for (i = 0; i < 8; i++)
		fres[i] = ((n & (0x80 >> i) ? fc[i] : tolower(fc[i])));
	fres[i] = 0;
	return fres;
}

ostream& operator <<(ostream& os, const Z80& cpu)
{
	string dis;
	uint16_t pc = cpu.PC();
	const uint16_t timing = cpu.instructionTStatesPair(pc);
	const bool alternate_timing = cpu.instructionUsesAlternateTiming(pc);
	const uint8_t opcode_tstates = alternate_timing
		? static_cast<uint8_t>(timing >> 8)
		: static_cast<uint8_t>(timing);
	const uint64_t total_tstates = cpu.Clock();


	os 	<< setfill('0') << hex << setw(4) << cpu.AF() << ',' << setw(8)
		<< flags(cpu.F()) << ',' << hex << setw(4)
		<< cpu.BC() << ',' << hex << setw(4) << cpu.DE() << ','
		<< hex << setw(4) << cpu.HL() << ',' << hex << setw(4)
		<< cpu.IX() << ',' << hex << setw(4) << cpu.IY()
		<< ',' << hex << setw(4) << cpu.IR() << ',' << hex
		<< setw(4) << cpu.SP() << ',' << hex << setw(4)
		<< cpu.AF_()
		<< ',' << hex << setw(4)
		<< cpu.BC_()
		<< ',' << hex << setw(4)
		<< cpu.DE_()
		<< ',' << hex << setw(4)
		<< cpu.HL_()
		<< ',' << setfill(' ') << dec << setw(2)
		<< (uint16_t) cpu.IFF() << ',' << dec << setw(2)
		<< cpu.IM() << ','
		<< setfill('0') << hex << setw(4) << pc << "; ";

	dis = cpu.dis_Decode(pc);
	while( dis.length() < 20)
		dis += ' ';

	for (int i = cpu.PC(); i < cpu.PC() + 5; i++)
		if (i < pc)
			os << hex << setw(2) << setfill('0') << (unsigned) cpu.rmem(i) << ' ';
		else
			os << "   ";
	os << ": " << dis << "  T=" << dec << static_cast<unsigned>(opcode_tstates);

	// The trace line describes the instruction at PC before it is executed.
	// Therefore include that instruction in the displayed cumulative total.
	os << "  Total=" << (total_tstates + opcode_tstates);
	return os;
}

#include <stdint.h>
#include <stdbool.h>

// Union zur Dekodierung des Opcodes (nach http://www.z80.info/decoding.htm)
typedef union opc {
    uint8_t b;
    struct {
        uint8_t z : 3; // Bits 2-0 (3rd octal digit)
        uint8_t y : 3; // Bits 5-3 (2nd octal digit)
        uint8_t x : 2; // Bits 7-6 (1st octal digit)
    };
    struct {
        uint8_t _ : 3;
        uint8_t q : 1; // Bit 3
        uint8_t p : 2; // Bits 5-4
    };
} opc_t;

// Funktion zur Berechnung der T-States basierend auf dem Program Counter (PC)
// pc zeigt auf den Speicher, der die Instruktionsbytes enthält
// condition_met gibt an, ob eine bedingte Instruktion (z.B. JR cc) erfüllt ist
uint32_t calculate_t_states(const uint8_t* pc, bool condition_met) {
    uint32_t t_states = 0;
    opc_t opcode;
    uint8_t prefix = 0x00;
    uint8_t second_prefix = 0x00;
    uint8_t pc_offset = 1;

    // Erster Byte lesen
    opcode.b = pc[0];

    // Schritt 1: Präfixe analysieren
    if (opcode.b == 0xDD || opcode.b == 0xFD) {
        prefix = opcode.b;
        t_states += 4; // M1-Zyklus für DD oder FD (4 T-States)
        opcode.b = pc[pc_offset++]; // Nächster Byte
        if (opcode.b == 0xCB) {
            second_prefix = opcode.b;
            t_states += 4; // M1-Zyklus für CB (4 T-States)
            uint8_t offset = pc[pc_offset++]; // Offset-Byte d
            opc_t bit_opcode;
            bit_opcode.b = pc[pc_offset++]; // Bitoperations-Opcode
            t_states += 3; // M2-Zyklus: Memory Read für Offset (3 T-States)
            t_states += 4; // M3-Zyklus: Opcode Fetch für Bitoperation (4 T-States)
            t_states += 2; // M4-Zyklus: Adressberechnung IX+d (2 T-States)
            t_states += 3; // M5-Zyklus: Memory Read für Wert an (IX+d) (3 T-States)
            // Prüfen, ob es eine Schreiboperation ist (SET, RES, Shifts)
            bool is_bit_write = (bit_opcode.b >= 0x80); // SET, RES, Shifts haben Opcodes >= 0x80
            if (is_bit_write) {
                t_states += 3; // M6-Zyklus: Memory Write (3 T-States)
            } else {
                t_states += 1; // M6-Zyklus: Interne Operation für BIT (1 T-State)
            }
            return t_states; // DD CB/FD CB hat feste Zyklen, Rückgabe
        }
    } else if (opcode.b == 0xCB || opcode.b == 0xED) {
        prefix = opcode.b;
        t_states += 4; // M1-Zyklus für Präfix (4 T-States)
        opcode.b = pc[pc_offset++]; // Nächster Byte
    }

    // Schritt 2: M1-Zyklus für Haupt-Opcode
    t_states += 4; // Standard M1-Zyklus (Opcode Fetch, 4 T-States)

    // Schritt 3: Instruktionstyp basierend auf x, y, z analysieren
    // x=0: Verschiedene Instruktionen
    if (opcode.x == 0) {
        if (opcode.z == 0) {
            if (opcode.y == 0) return t_states; // NOP (4 T-States)
            if (opcode.y == 1) { // EX AF, AF'
                return t_states; // 4 T-States
            }
            if (opcode.y == 2) { // DJNZ d
                t_states += 3; // Memory Read für d
                if (condition_met) t_states += 5; // Interne Zyklen für Sprung
                return t_states; // 8 oder 13 T-States
            }
            if (opcode.y == 3) { // JR d
                t_states += 3; // Memory Read für d
                if (condition_met) t_states += 5; // Interne Zyklen für Sprung
                return t_states; // 7 oder 12 T-States
            }
            if (opcode.y >= 4) { // JR cc, d
                t_states += 3; // Memory Read für d
                if (condition_met) t_states += 5; // Interne Zyklen für Sprung
                return t_states; // 7 oder 12 T-States
            }
        }
        if (opcode.z == 1) { // LD rp, nn oder ADD HL, rp
            t_states += 6; // 2 Memory Reads für nn (2 × 3 T-States)
            if (opcode.q == 1) t_states += 1; // ADD HL, rp hat 1 internen Zyklus
            return t_states; // 10 (LD) oder 11 (ADD) T-States
        }
        if (opcode.z == 2) { // Verschiedene Loads
            t_states += 3; // Memory Read oder Write
            if (opcode.y == 2 || opcode.y == 3) t_states += 3; // LD (nn), A oder LD A, (nn)
            return t_states; // 7 oder 10 T-States
        }
        if (opcode.z == 3) { // INC/DEC rp
            t_states += 2; // Interne Zyklen
            return t_states; // 6 T-States
        }
        if (opcode.z == 4 || opcode.z == 5) { // INC/DEC r
            return t_states; // 4 T-States
        }
        if (opcode.z == 6) { // LD r, n
            t_states += 3; // Memory Read für n
            return t_states; // 7 T-States
        }
        if (opcode.z == 7) { // RLCA, RRCA, etc.
            return t_states; // 4 T-States
        }
    }

    // x=1: 8-Bit Loads
    if (opcode.x == 1) {
        if (opcode.z == 6 && opcode.y == 6) return t_states; // HALT (4 T-States)
        if (opcode.z == 6) { // LD r, (HL)
            t_states += 3; // Memory Read für (HL)
            return t_states; // 7 T-States
        }
        if (opcode.y == 6) { // LD (HL), r
            t_states += 3; // Memory Write für (HL)
            return t_states; // 7 T-States
        }
        return t_states; // LD r, r' (4 T-States)
    }

    // x=2: 8-Bit Arithmetic
    if (opcode.x == 2) {
        if (opcode.z == 6) { // z.B. ADD A, (HL)
            t_states += 3; // Memory Read für (HL)
            return t_states; // 7 T-States
        }
        return t_states; // z.B. ADD A, r (4 T-States)
    }

    // x=3: Sprünge, I/O, etc.
    if (opcode.x == 3) {
        if (opcode.z == 0) { // RET cc
            t_states += 1; // Interne Zyklen
            if (condition_met) t_states += 6; // 2 Memory Reads für Stack
            return t_states; // 5 oder 11 T-States
        }
        if (opcode.z == 1) { // POP rp, RET, EXX, JP (HL), etc.
            if (opcode.y == 0 || opcode.y == 4) { // POP rp
                t_states += 6; // 2 Memory Reads für Stack
                return t_states; // 10 T-States
            }
            if (opcode.y == 1) return t_states; // RET, EXX (4 T-States)
            if (opcode.y == 5) return t_states; // JP (HL), LD SP, HL (4 T-States)
        }
        if (opcode.z == 2) { // JP cc, nn
            t_states += 6; // 2 Memory Reads für nn
            return t_states; // 10 T-States
        }
        if (opcode.z == 3) { // JP nn, CB, OUT, IN, etc.
            if (opcode.y == 0) { // JP nn
                t_states += 6; // 2 Memory Reads für nn
                return t_states; // 10 T-States
            }
            if (opcode.y == 3) { // OUT (n), A
                t_states += 3; // Memory Read für n
                t_states += 4; // I/O Write
                return t_states; // 11 T-States
            }
            if (opcode.y == 5) { // IN A, (n)
                t_states += 3; // Memory Read für n
                t_states += 4; // I/O Read
                return t_states; // 11 T-States
            }
        }
        if (opcode.z == 4) { // CALL cc, nn
            t_states += 6; // 2 Memory Reads für nn
            if (condition_met) t_states += 7; // Interne Zyklen + 2 Memory Writes
            return t_states; // 10 oder 17 T-States
        }
        if (opcode.z == 6) { // z.B. ADD A, n
            t_states += 3; // Memory Read für n
            return t_states; // 7 T-States
        }
    }

    // CB-Instruktionen
    if (prefix == 0xCB) {
        if (opcode.z == 0) { // Rotations/Shifts
            if (opcode.y == 6) { // z.B. RL (HL)
                t_states += 3; // Memory Read
                t_states += 4; // Interne Zyklen
                t_states += 3; // Memory Write
                return t_states; // 14 T-States
            }
            return t_states; // z.B. RL r (8 T-States)
        }
        if (opcode.z == 1) { // BIT n, r
            if (opcode.y == 6) { // BIT n, (HL)
                t_states += 3; // Memory Read
                t_states += 1; // Interne Zyklen
                return t_states; // 12 T-States
            }
            return t_states; // BIT n, r (8 T-States)
        }
        if (opcode.z == 2 || opcode.z == 3) { // RES/SET n, r
            if (opcode.y == 6) { // RES/SET n, (HL)
                t_states += 3; // Memory Read
                t_states += 4; // Interne Zyklen
                t_states += 3; // Memory Write
                return t_states; // 15 T-States
            }
            return t_states; // RES/SET n, r (8 T-States)
        }
    }

    // ED-Instruktionen (Platzhalter)
    if (prefix == 0xED) {
        if (opcode.b == 0xB0) { // LDIR
            return 21; // 21 T-States pro Durchlauf
        }
        return 0; // Unbekannte ED-Instruktion, Dokumentation konsultieren
    }

    // Standardfall: Unbekannte Instruktion
    return t_states; // 4 T-States (Minimum)
}
#if 0
// Beispiel: Hauptprogramm zum Testen
int main() {
    // Beispiel-Speicher mit Instruktionen
    uint8_t memory[] = {
        0x78,                    // LD A, B (x=1, y=7, z=0)
        0x3A, 0x00, 0x10,       // LD A, (0x1000) (x=0, y=7, z=2)
        0xDD, 0xCB, 0x05, 0x46, // BIT 0, (IX+5)
        0xDD, 0xCB, 0x05, 0xC6, // SET 0, (IX+5)
        0x28, 0x10,             // JR Z, d (x=0, y=5, z=0)
        0xDB, 0x01              // IN A, (0x01) (x=3, y=5, z=3)
    };

    // Testfälle
    printf("LD A, B: %u T-States\n", calculate_t_states(&memory[0], false)); // 4
    printf("LD A, (nn): %u T-States\n", calculate_t_states(&memory[1], false)); // 13
    printf("BIT 0, (IX+5): %u T-States\n", calculate_t_states(&memory[4], false)); // 20
    printf("SET 0, (IX+5): %u T-States\n", calculate_t_states(&memory[8], false)); // 23
    printf("JR Z, d (erfüllt): %u T-States\n", calculate_t_states(&memory[12], true)); // 12
    printf("IN A, (0x01): %u T-States\n", calculate_t_states(&memory[14], false)); // 11

    return 0;
}
#endif
