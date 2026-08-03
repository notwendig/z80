/*
 * Z80Exception.cpp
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

#include "Z80Exception.h"
#include <typeinfo>

Z80Exception::Z80Exception(exid_t exid, const char* const msg, const Z80* const z80, const char * const file, int line)
	:pZ80_(z80)
	,file_(file)
	,line_(line)
	,msg_(msg)
	,exid_(exid)
	{}

const char* Z80Exception::what() const throw()
{
	return msg_;
}

Z80Exception::exid_t Z80Exception::exid(void) const
{
	return exid_;
}
