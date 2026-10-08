// Copyright (c) 2005, Rodrigo Braz Monteiro
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

#include "about_content.h"
#include "version.h"
#include <boost/locale/message.hpp>
#include <format>
namespace aegisub::gacui {
std::string AboutCredits() {
	std::string translatorCredit = boost::locale::translate("Translated into LANGUAGE by PERSON\n").str();
	if (translatorCredit == ("Translated into LANGUAGE by PERSON\n"))
		translatorCredit.clear();

	std::string aboutString = ("Aegisub ");
	aboutString += GetAegisubShortVersionString();
	aboutString += (".\n"
					"Copyright (c) 2005-2020 Rodrigo Braz Monteiro, Niels Martin Hansen, Thomas Goyne et al.\n\n"
					"Programmers:\n"
					"    Alysson Souza e Silva\n"
					"    Amar Takhar\n"
					"    Charlie Jiang\n"
					"    Dan Donovan\n"
					"    Daniel Moscoviter\n"
					"    David Conrad\n"
					"    David Lamparter\n"
					"    Eric Batalitzky\n"
					"    Evgeniy Stepanov\n"
					"    Fredrik Mellbin\n"
					"    Grigori Goronzy\n"
					"    Karl Blomster\n"
					"    Mike Matsnev\n"
					"    Moritz Brunner\n"
					"    Muhammad Lukman Nasaruddin\n"
					"    Niels Martin Hansen\n"
					"    Patryk Pomykalski\n"
					"    Qirui Wang\n"
					"    Ravi Pinjala\n"
					"    Rodrigo Braz Monteiro\n"
					"    Simone Cociancich\n"
					"    Thomas Goyne\n"
					"User manual written by:\n"
					"    Karl Blomster\n"
					"    Niels Martin Hansen\n"
					"    Rodrigo Braz Monteiro\n"
					"Icons by:\n"
					"    Philip Cash\n"
					"Additional thanks to:\n"
					"    Mentar\n"
					"    Sigurd Tao Lyngse\n"
					"    Everyone in the Aegisub IRC channel\n"
					"    Everyone who ever reported a bug\n");
	aboutString += translatorCredit;
	aboutString += ("\n"
					"Aegisub includes portions from the following other projects:\n"
					"    wxWidgets - Copyright (c) Julian Smart, Robert Roebling et al;\n"
					"    wxStyledTextCtrl - Copyright (c) Robin Dunn, Neil Hodgson;\n"
					"    Scintilla - Copyright (c) Neil Hodgson;\n"
					"    Boost - Copyright (c) Beman Dawes, David Abrahams et al;\n"
					"    UniversalCharDet - Copyright (c) Netscape Communications Corp.;\n"
					"    ICU - Copyright (c) International Business Machines Corp.;\n"
					"    Lua - Copyright (c) Lua.org, PUC-Rio;\n"
					"    LuaJIT - Copyright (c) Mike Pall;\n"
					"    luabins - Copyright (c) Alexander Gladysh;\n");
#ifdef LUA_WITH_LUASOCKET
	aboutString += ("    LuaSocket - Copyright (c) Diego Nehab;\n");
#endif
#ifdef WITH_HUNSPELL
	aboutString += ("    Hunspell - Copyright (c) Kevin Hendricks;\n");
#endif
#ifdef WITH_PORTAUDIO
	aboutString += ("    PortAudio - Copyright (c) Ross Bencina, Phil Burk;\n");
#endif
#ifdef WITH_FFMS2
	aboutString += ("    FFmpeg - Copyright (c) Fabrice Bellard;\n"
					"    FFMS2 - Copyright (c) Fredrik Mellbin;\n");
#endif
#ifdef WITH_AVISYNTH
	aboutString += ("    Avisynth 2.5 - Copyright (c) Ben Rudiak-Gould et al;\n");
#endif
#ifdef WITH_CSRI
	aboutString += ("    csri - Copyright (c) David Lamparter;\n");
#ifdef _WIN32
	aboutString += ("    vsfilter - Copyright (c) Gabest et al;\n");
#endif
#endif
	aboutString += ("    libass - Copyright (c) Evgeniy Stepanov, Grigori Goronzy;\n");
#if AEGISUB_MATROSKA_PARSING
	aboutString += ("    libebml - Copyright (c) Steve Lhomme;\n"
					"    libmatroska - Copyright (c) Steve Lhomme;\n");
#else
	aboutString += ("    Matroska Parser - Copyright (c) Mike Matsnev;\n");
#endif
	aboutString += ("    Freetype - Copyright (c) David Turner, Robert Wilhelm, Werner Lemberg;\n"
					"    Fontconfig - Copyright (c) Keith Packard et al;\n");
#ifdef WITH_FFTW3
	aboutString += ("    FFTW - Copyright (c) Matteo Frigo, Massachusetts Institute of Technology;\n");
#endif
#ifdef WITH_PFFFT
	aboutString += ("    PFFFT/FFTPACK - Copyright (c) Dario Mambro, Hayati Ayguen, Julien Pommier, University Corporation for Atmospheric Research;\n");
#endif
	aboutString += boost::locale::translate("\nSee the help file for full credits.\n").str();
#ifdef BUILD_CREDIT
	aboutString += std::format("Built by {} on {}.", GetAegisubBuildCredit(), GetAegisubBuildTime());
#endif

	for (std::size_t pos = 0; (pos = aboutString.find("(c)", pos)) != std::string::npos; pos += 2)
		aboutString.replace(pos, 3, "©");
	return aboutString;
}
}