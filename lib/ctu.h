/* -*- C++ -*-
 * Cppcheck - A tool for static C/C++ code analysis
 * Copyright (C) 2007-2025 Cppcheck team.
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
#ifndef ctuH
#define ctuH
//---------------------------------------------------------------------------

#include "config.h"
#include "check.h"
#include "errorlogger.h"
#include "mathlib.h"
#include "vfvalue.h"

#include <cstdint>
#include <list>
#include <map>
#include <string>
#include <utility>
#include <vector>

class Function;
class Settings;
class Token;
class Tokenizer;

namespace tinyxml2 {
    class XMLElement;
}

/// @addtogroup Core
/// @{


/** @brief Whole program analysis (ctu=Cross Translation Unit) */
namespace CTU {
    class CPPCHECKLIB FileInfo : public Check::FileInfo {
    public:
        enum class InvalidValueType : std::uint8_t { null, uninit, bufferOverflow };

        std::string toString() const override;

        struct Location {
            Location() = default;
            Location(const Tokenizer &tokenizer, const Token *tok);
            Location(std::string fileName, nonneg int lineNumber, nonneg int column) : fileName(std::move(fileName)), lineNumber(lineNumber), column(column) {}
            std::string fileName;
            nonneg int lineNumber{};
            nonneg int column{};
        };

        struct Value {
            Value& operator=(const ValueFlow::Value& val) & {
                value = val.intvalue;
                unknownFunctionReturn = val.unknownFunctionReturn;
                return *this;
            }
            MathLib::bigint value{};
            ValueFlow::Value::UnknownFunctionReturn unknownFunctionReturn{};
        };

        struct UnsafeUsage {
            UnsafeUsage() = default;
            UnsafeUsage(std::string myId, nonneg int myArgNr, std::string myArgumentName, Location location, MathLib::bigint value)
                : myId(std::move(myId))
                , myArgNr(myArgNr)
                , myArgumentName(std::move(myArgumentName))
                , location(std::move(location))
                , value(value) {}
            std::string myId;
            nonneg int myArgNr{};
            std::string myArgumentName;
            Location location;
            MathLib::bigint value{};
            std::string toString() const;
        };

        /**
         * An access such as "p[i]" or "p[i+1]" in a function where "p" is a pointer
         * parameter and "i" is an int parameter. @c indexOffset is the constant that
         * is added to the index parameter (0 for "p[i]", +k for "p[i+k]" / "p[k+i]",
         * -k for "p[i-k]").
         */
        struct ParameterIndexUsage {
            std::string myId;
            int ptrArgNr{};
            std::string ptrArgumentName;
            int indexArgNr{};
            MathLib::bigint indexOffset{};
            int elementType{}; ///< ValueType::Type of the pointed-to element (0 = unknown)
            MathLib::bigint elementSize{}; ///< size of one element in bytes
            Location location;
            std::string toString() const;
        };

        /**
         * A parameter is forwarded from a function to a called function.
         * For a pointer parameter the pointed-to data is forwarded unchanged. For an
         * int parameter the called function receives <code>my parameter + offset</code>.
         * Records are per call site and argument so that a pointer forward and an int
         * forward can be correlated by their shared location.
         */
        struct ParameterForward {
            enum class Kind : std::uint8_t { pointer, integer };
            ParameterForward() = default;
            ParameterForward(Kind kind,
                             std::string myId,
                             int myArgNr,
                             std::string callId,
                             int callArgNr,
                             std::string callFunctionName,
                             std::string callArgumentExpression,
                             Location location,
                             MathLib::bigint offset,
                             int elementType,
                             MathLib::bigint elementSize)
                : kind(kind)
                , myId(std::move(myId))
                , myArgNr(myArgNr)
                , callId(std::move(callId))
                , callArgNr(callArgNr)
                , callFunctionName(std::move(callFunctionName))
                , callArgumentExpression(std::move(callArgumentExpression))
                , location(std::move(location))
                , offset(offset)
                , elementType(elementType)
                , elementSize(elementSize) {}
            Kind kind{Kind::pointer};
            std::string myId;      ///< function that forwards the parameter
            int myArgNr{};         ///< 1-based parameter number in the forwarding function
            std::string callId;    ///< called function id
            int callArgNr{};       ///< 1-based argument number in the called function
            std::string callFunctionName;
            std::string callArgumentExpression;
            Location location;     ///< call site location
            MathLib::bigint offset{}; ///< integer forwarding: called value = my value + offset
            int elementType{};     ///< pointer forwarding: ValueType::Type (0 = unknown)
            MathLib::bigint elementSize{}; ///< pointer forwarding: element size in bytes
            std::string toString() const;
            bool loadFromXml(const tinyxml2::XMLElement *xmlElement);
        };

        /**
         * A concrete value passed at a call site: either the size in bytes of an array
         * argument with a compile-time known dimension, or a known integer argument.
         */
        struct ParameterArgument {
            enum class Kind : std::uint8_t { buffer, integer };
            ParameterArgument() = default;
            ParameterArgument(Kind kind,
                              std::string callId,
                              int callArgNr,
                              std::string callFunctionName,
                              std::string callArgumentExpression,
                              Location location,
                              MathLib::bigint value,
                              int elementType,
                              MathLib::bigint elementSize)
                : kind(kind)
                , callId(std::move(callId))
                , callArgNr(callArgNr)
                , callFunctionName(std::move(callFunctionName))
                , callArgumentExpression(std::move(callArgumentExpression))
                , location(std::move(location))
                , value(value)
                , elementType(elementType)
                , elementSize(elementSize) {}
            Kind kind{Kind::buffer};
            std::string callId;
            int callArgNr{};
            std::string callFunctionName;
            std::string callArgumentExpression;
            Location location;
            MathLib::bigint value{}; ///< bytes for a buffer, the value for an integer
            int elementType{};       ///< buffer element ValueType::Type
            MathLib::bigint elementSize{}; ///< buffer element size in bytes
            std::string toString() const;
            bool loadFromXml(const tinyxml2::XMLElement *xmlElement);
        };

        class CallBase {
        public:
            CallBase() = default;
            CallBase(std::string callId, int callArgNr, std::string callFunctionName, Location loc)
                : callId(std::move(callId)), callArgNr(callArgNr), callFunctionName(std::move(callFunctionName)), location(std::move(loc))
            {}
            CallBase(const Tokenizer &tokenizer, const Token *callToken);
            virtual ~CallBase() = default;
            CallBase(const CallBase&) = default;
            std::string callId;
            int callArgNr{};
            std::string callFunctionName;
            Location location;
        protected:
            std::string toBaseXmlString() const;
            bool loadBaseFromXml(const tinyxml2::XMLElement *xmlElement);
        };

        class FunctionCall : public CallBase {
        public:
            std::string callArgumentExpression;
            Value callArgValue;
            ValueFlow::Value::ValueType callValueType;
            std::vector<ErrorMessage::FileLocation> callValuePath;
            bool warning;

            std::string toXmlString() const;
            bool loadFromXml(const tinyxml2::XMLElement *xmlElement);
        };

        class NestedCall : public CallBase {
        public:
            NestedCall() = default;

            NestedCall(std::string myId, nonneg int myArgNr, const std::string &callId, nonneg int callArgnr, const std::string &callFunctionName, const Location &location)
                : CallBase(callId, callArgnr, callFunctionName, location),
                myId(std::move(myId)),
                myArgNr(myArgNr) {}

            NestedCall(const Tokenizer &tokenizer, const Function *myFunction, const Token *callToken);

            std::string toXmlString() const;
            bool loadFromXml(const tinyxml2::XMLElement *xmlElement);

            std::string myId;
            nonneg int myArgNr{};
        };

        std::list<FunctionCall> functionCalls;
        std::list<NestedCall> nestedCalls;
        std::list<ParameterIndexUsage> parameterIndexUsages;
        std::list<ParameterForward> parameterForwards;
        std::list<ParameterArgument> parameterArguments;

        void loadFromXml(const tinyxml2::XMLElement *xmlElement);
        std::map<std::string, std::list<const CallBase *>> getCallsMap() const;

        /** @brief map call id -> parameter forwards that call targets */
        std::map<std::string, std::list<const ParameterForward *>> getParameterForwardsMap() const;

        /** @brief map call id -> concrete parameter values at that call */
        std::map<std::string, std::list<const ParameterArgument *>> getParameterArgumentsMap() const;

        static std::list<ErrorMessage::FileLocation> getErrorPath(InvalidValueType invalidValue,
                                                                  const UnsafeUsage &unsafeUsage,
                                                                  const std::map<std::string, std::list<const CallBase *>> &callsMap,
                                                                  const char info[],
                                                                  const FunctionCall ** functionCallPtr,
                                                                  bool warning,
                                                                  int maxCtuDepth,
                                                                  ValueFlow::Value::UnknownFunctionReturn *unknownFunctionReturn = nullptr);
    };

    CPPCHECKLIB std::string toString(const std::list<FileInfo::UnsafeUsage> &unsafeUsage);

    CPPCHECKLIB std::string toString(const std::list<FileInfo::ParameterIndexUsage> &parameterIndexUsages);

    CPPCHECKLIB std::string toString(const std::list<FileInfo::ParameterForward> &parameterForwards);

    CPPCHECKLIB std::string toString(const std::list<FileInfo::ParameterArgument> &parameterArguments);

    CPPCHECKLIB std::string getFunctionId(const Tokenizer &tokenizer, const Function *function);

    /** @brief Parse current TU and extract file info */
    CPPCHECKLIB RET_NONNULL FileInfo *getFileInfo(const Tokenizer &tokenizer);

    /**
     * @brief Collect unconditional uses of a pointer parameter indexed by an int parameter.
     * Only the restricted patterns p[i], p[i+k], p[k+i], p[i-k] with constant integer k
     * are recognized. Parameters that are modified or passed on before the access are
     * not reported.
     */
    CPPCHECKLIB std::list<FileInfo::ParameterIndexUsage> getParameterIndexUsages(const Tokenizer &tokenizer, const Settings &settings);

    /**
     * @brief Collect straight-line forwards of pointer and int parameters to called
     * functions, together with the constant integer adjustment of the forwarded value.
     */
    CPPCHECKLIB std::list<FileInfo::ParameterForward> getParameterForwards(const Tokenizer &tokenizer, const Settings &settings);

    /**
     * @brief Collect concrete parameter values at call sites: compile-time known array
     * sizes (in bytes) and known integer arguments.
     */
    CPPCHECKLIB std::list<FileInfo::ParameterArgument> getParameterArguments(const Tokenizer &tokenizer, const Settings &settings);

    CPPCHECKLIB std::list<FileInfo::UnsafeUsage> getUnsafeUsage(const Tokenizer &tokenizer, const Settings &settings, bool (*isUnsafeUsage)(const Settings &settings, const Token *argtok, FileInfo::Value *value));

    CPPCHECKLIB std::list<FileInfo::UnsafeUsage> loadUnsafeUsageListFromXml(const tinyxml2::XMLElement *xmlElement);

    CPPCHECKLIB std::list<FileInfo::ParameterIndexUsage> loadParameterIndexUsageListFromXml(const tinyxml2::XMLElement *xmlElement);

    CPPCHECKLIB std::list<FileInfo::ParameterForward> loadParameterForwardListFromXml(const tinyxml2::XMLElement *xmlElement);

    CPPCHECKLIB std::list<FileInfo::ParameterArgument> loadParameterArgumentListFromXml(const tinyxml2::XMLElement *xmlElement);
}

/// @}
//---------------------------------------------------------------------------
#endif // ctuH
