/*
 * Z80Exception.h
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

#ifndef Z80EXCEPTION_H_
#define Z80EXCEPTION_H_

#include <exception>

class Z80;

class Z80Exception : public std::exception
{
public:

	typedef enum {
			EXZ_RESET,
			EXZ_RECURSIVE,
			EXZ_SYSTEM
	} exid_t;

	explicit Z80Exception(exid_t exid, const char* const msg, const Z80* const z80, const char * const file, int line);
	virtual const char* what() const throw();
	exid_t exid(void) const;

	const Z80  * const pZ80_;
	const char * const file_;
	const int          line_;

protected:
	const char * msg_;
	const exid_t exid_;
};

#define Z80EXCEPTION(exid) Z80Exception(exid, #exid, this, __FILE__, __LINE__)


#endif /* Z80EXCEPTION_H_ */
