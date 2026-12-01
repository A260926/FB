/*
 * Cppcheck - A tool for static C/C++ code analysis
 * Copyright (C) 2007-2026 Cppcheck team.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

//---------------------------------------------------------------------------
#ifndef checkasyncsignalH
#define checkasyncsignalH
//---------------------------------------------------------------------------

#include "config.h"

#include <string>
#include <vector>

class Token;
class Tokenizer;
class Settings;
class Function;

/// @addtogroup Checks
/// @{

/**
 * @brief Find async-signal-unsafe calls reachable from POSIX signal handlers
 *
 * Restricted to the C functions of one translation unit, working on the real
 * Tokenizer/SymbolDatabase/AST/ValueFlow information. signal()/sigaction()
 * registrations are tracked with flow-sensitive local state (function pointer
 * variables, local sigaction objects and their aliases); the reachable call
 * graph - callback parameters, forwarding and (mutual) recursion included -
 * is then walked to precisely modelled unsafe library calls.
 */
namespace AsyncSignal {

class Engine;

struct Registration {
    Registration() = default;
    Registration(const Token* rt, const Function* h, bool sa)
        : regTok(rt), handler(h), viaSigaction(sa) {}
    const Token* regTok = nullptr;   // signal()/sigaction() call token
    const Function* handler = nullptr;
    bool viaSigaction = false;
};

struct DangerousPath {
    // registration, handler entry, every intermediate call, final unsafe call
    std::vector<const Token*> path;
    const Token* unsafeTok = nullptr;
    std::string unsafeName;
};

class CPPCHECKLIB Analysis {
public:
    Analysis(const Tokenizer &tokenizer, const Settings &settings);
    ~Analysis();

    const std::vector<Registration>& registrations() const;
    std::vector<DangerousPath> findDangerousPaths() const;

private:
    Engine* mImpl;
};

} // namespace AsyncSignal

/// @}
//---------------------------------------------------------------------------
#endif // checkasyncsignalH
