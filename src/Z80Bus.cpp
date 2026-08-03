/*
 * Z80Bus.cpp
 *
 *  Created on: 27.08.2014
 *      Author: juergen (@notwendiger)
 *
 *
 *  Copyright 2014 by Juergen Willi Sievers <notwendig@nadisoft.de>
 *
 * This file is part of Z80 open source application.
 *
 * The Z80 open source application is free software:
 * you can redistribute it and/or modify it under the terms of the
 * GNU General Public  License as published by the Free Software Foundation,
 * either version 3 of the License, or any later version.
 *
 * Some open source application is distributed in the hope that it will
 * be useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Foobar.  If not, see <http://www.gnu.org/licenses/>.
 *
 * @license GPL-3.0+ <http://spdx.org/licenses/GPL-3.0+>
 */

#include "Z80Bus.h"

const char* const Z80Bus::bus_label_ = "#dir,time,addr,m1,memreq,ioreq,rd,wr,refresh,busack,halt,data,wait,intreq,nmireq,reset,busreq";

ostream& operator << (ostream& os, const Z80Bus& bus)
{
#ifdef GNUPLOT
    os << (Z80Bus::address_t) bus << '\t'
       << bus[M1] 		<< '\t'
       << bus[MEMREQ] 	<< '\t'
       << bus[IOREQ] 	<< '\t'
       << bus[RD] 		<< '\t'
       << bus[WR] 		<< '\t'
       << bus[REFRESH] 	<< '\t'
       << bus[BUSACK] 	<< '\t'
       << bus[HALT] 	<< '\t'
       << (Z80Bus::data_t)bus	<< '\t'
       << bus[WAIT] 	<< '\t'
       << bus[INTREQ] 	<< '\t'
       << bus[NMIREQ] 	<< '\t'
       << bus[RESET] 	<< '\t'
       << bus[BUSREQ] ;
#else
    (void) bus;
#endif
    return os;
}
