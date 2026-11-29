/*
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
#include "ctu.h"

#include "astutils.h"
#include "errortypes.h"
#include "settings.h"
#include "symboldatabase.h"
#include "token.h"
#include "tokenize.h"
#include "tokenlist.h"
#include "utils.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>  // back_inserter
#include <sstream>
#include <utility>
#include <vector>

#include "xml.h"
//---------------------------------------------------------------------------

static constexpr char ATTR_CALL_ID[] = "call-id";
static constexpr char ATTR_CALL_FUNCNAME[] = "call-funcname";
static constexpr char ATTR_CALL_ARGNR[] = "call-argnr";
static constexpr char ATTR_CALL_ARGEXPR[] = "call-argexpr";
static constexpr char ATTR_CALL_ARGVALUETYPE[] = "call-argvaluetype";
static constexpr char ATTR_CALL_ARGVALUE[] = "call-argvalue";
static constexpr char ATTR_CALL_UNKNOWN_FUNCTION_RETURN[] = "call-argvalue-ufr";
static constexpr char ATTR_WARNING[] = "warning";
static constexpr char ATTR_LOC_FILENAME[] = "file";
static constexpr char ATTR_LOC_LINENR[] = "line";
static constexpr char ATTR_LOC_COLUMN[] = "col";
static constexpr char ATTR_INFO[] = "info";
static constexpr char ATTR_MY_ID[] = "my-id";
static constexpr char ATTR_MY_ARGNR[] = "my-argnr";
static constexpr char ATTR_MY_ARGNAME[] = "my-argname";
static constexpr char ATTR_VALUE[] = "value";
static constexpr char ATTR_INDEX_ARGNR[] = "index-argnr";
static constexpr char ATTR_INDEX_OFFSET[] = "index-offset";
static constexpr char ATTR_ELEMENT_TYPE[] = "element-type";
static constexpr char ATTR_ELEMENT_SIZE[] = "element-size";
static constexpr char ATTR_KIND[] = "kind";
static constexpr char ATTR_CALL_ARGEXPR_FWD[] = "call-argexpr";
static constexpr char ATTR_OFFSET[] = "offset";

std::string CTU::getFunctionId(const Tokenizer &tokenizer, const Function *function)
{
    return tokenizer.list.file(function->tokenDef) + ':' + std::to_string(function->tokenDef->linenr()) + ':' + std::to_string(function->tokenDef->column());
}

CTU::FileInfo::Location::Location(const Tokenizer &tokenizer, const Token *tok)
    : fileName(tokenizer.list.file(tok))
    , lineNumber(tok->linenr())
    , column(tok->column())
{}

std::string CTU::FileInfo::toString() const
{
    std::ostringstream out;

    // Function calls..
    for (const CTU::FileInfo::FunctionCall &functionCall : functionCalls) {
        out << functionCall.toXmlString();
    }

    // Nested calls..
    for (const CTU::FileInfo::NestedCall &nestedCall : nestedCalls) {
        out << nestedCall.toXmlString() << "\n";
    }

    if (!parameterIndexUsages.empty())
        out << "  <parameter-index-usage>\n" << CTU::toString(parameterIndexUsages) << "  </parameter-index-usage>\n";

    if (!parameterForwards.empty())
        out << "  <parameter-forwarding>\n" << CTU::toString(parameterForwards) << "  </parameter-forwarding>\n";

    if (!parameterArguments.empty())
        out << "  <parameter-arguments>\n" << CTU::toString(parameterArguments) << "  </parameter-arguments>\n";

    return out.str();
}

std::string CTU::FileInfo::CallBase::toBaseXmlString() const
{
    std::ostringstream out;
    out << " " << ATTR_CALL_ID << "=\"" << callId << "\""
        << " " << ATTR_CALL_FUNCNAME << "=\"" << ErrorLogger::toxml(callFunctionName) << "\""
        << " " << ATTR_CALL_ARGNR << "=\"" << callArgNr << "\""
        << " " << ATTR_LOC_FILENAME << "=\"" << ErrorLogger::toxml(location.fileName) << "\""
        << " " << ATTR_LOC_LINENR << "=\"" << location.lineNumber << "\""
        << " " << ATTR_LOC_COLUMN << "=\"" << location.column << "\"";
    return out.str();
}

std::string CTU::FileInfo::FunctionCall::toXmlString() const
{
    std::ostringstream out;
    out << "<function-call"
        << toBaseXmlString()
        << " " << ATTR_CALL_ARGEXPR << "=\"" << ErrorLogger::toxml(callArgumentExpression) << "\""
        << " " << ATTR_CALL_ARGVALUETYPE << "=\"" << static_cast<int>(callValueType) << "\""
        << " " << ATTR_CALL_ARGVALUE << "=\"" << callArgValue.value << "\""
        << " " << ATTR_CALL_UNKNOWN_FUNCTION_RETURN << "=\"" << static_cast<int>(callArgValue.unknownFunctionReturn) << "\"";
    if (warning)
        out << " " << ATTR_WARNING << "=\"true\"";
    if (callValuePath.empty())
        out << "/>";
    else {
        out << ">\n";
        for (const ErrorMessage::FileLocation &loc : callValuePath)
            out << "  <path"
                << " " << ATTR_LOC_FILENAME << "=\"" << ErrorLogger::toxml(loc.getfile()) << "\""
                << " " << ATTR_LOC_LINENR << "=\"" << loc.line << "\""
                << " " << ATTR_LOC_COLUMN << "=\"" << loc.column << "\""
                << " " << ATTR_INFO << "=\"" << ErrorLogger::toxml(loc.getinfo()) << "\"/>\n";
        out << "</function-call>";
    }
    return out.str();
}

std::string CTU::FileInfo::NestedCall::toXmlString() const
{
    std::ostringstream out;
    out << "<function-call"
        << toBaseXmlString()
        << " " << ATTR_MY_ID << "=\"" << myId << "\""
        << " " << ATTR_MY_ARGNR << "=\"" << myArgNr << "\""
        << "/>";
    return out.str();
}

std::string CTU::FileInfo::UnsafeUsage::toString() const
{
    std::ostringstream out;
    out << "    <unsafe-usage"
        << " " << ATTR_MY_ID << "=\"" << myId << '\"'
        << " " << ATTR_MY_ARGNR << "=\"" << myArgNr << '\"'
        << " " << ATTR_MY_ARGNAME << "=\"" << myArgumentName << '\"'
        << " " << ATTR_LOC_FILENAME << "=\"" << ErrorLogger::toxml(location.fileName) << '\"'
        << " " << ATTR_LOC_LINENR << "=\"" << location.lineNumber << '\"'
        << " " << ATTR_LOC_COLUMN << "=\"" << location.column << '\"'
        << " " << ATTR_VALUE << "=\"" << value << "\""
        << "/>\n";
    return out.str();
}

std::string CTU::toString(const std::list<CTU::FileInfo::UnsafeUsage> &unsafeUsage)
{
    std::ostringstream ret;
    for (const CTU::FileInfo::UnsafeUsage &u : unsafeUsage)
        ret << u.toString();
    return ret.str();
}

std::string CTU::FileInfo::ParameterIndexUsage::toString() const
{
    std::ostringstream out;
    out << "    <parameter-index"
        << " " << ATTR_MY_ID << "=\"" << ErrorLogger::toxml(myId) << '\"'
        << " " << ATTR_MY_ARGNR << "=\"" << ptrArgNr << '\"'
        << " " << ATTR_MY_ARGNAME << "=\"" << ErrorLogger::toxml(ptrArgumentName) << '\"'
        << " " << ATTR_INDEX_ARGNR << "=\"" << indexArgNr << '\"'
        << " " << ATTR_INDEX_OFFSET << "=\"" << indexOffset << '\"'
        << " " << ATTR_ELEMENT_TYPE << "=\"" << elementType << '\"'
        << " " << ATTR_ELEMENT_SIZE << "=\"" << elementSize << '\"'
        << " " << ATTR_LOC_FILENAME << "=\"" << ErrorLogger::toxml(location.fileName) << '\"'
        << " " << ATTR_LOC_LINENR << "=\"" << location.lineNumber << '\"'
        << " " << ATTR_LOC_COLUMN << "=\"" << location.column << '\"'
        << "/>\n";
    return out.str();
}

std::string CTU::toString(const std::list<CTU::FileInfo::ParameterIndexUsage> &parameterIndexUsages)
{
    std::ostringstream ret;
    for (const CTU::FileInfo::ParameterIndexUsage &u : parameterIndexUsages)
        ret << u.toString();
    return ret.str();
}

std::string CTU::FileInfo::ParameterForward::toString() const
{
    std::ostringstream out;
    out << "    <parameter-forward"
        << " " << ATTR_KIND << "=\"" << (kind == Kind::pointer ? "pointer" : "integer") << '\"'
        << " " << ATTR_MY_ID << "=\"" << ErrorLogger::toxml(myId) << '\"'
        << " " << ATTR_MY_ARGNR << "=\"" << myArgNr << '\"'
        << " " << ATTR_CALL_ID << "=\"" << ErrorLogger::toxml(callId) << '\"'
        << " " << ATTR_CALL_ARGNR << "=\"" << callArgNr << '\"'
        << " " << ATTR_CALL_FUNCNAME << "=\"" << ErrorLogger::toxml(callFunctionName) << '\"'
        << " " << ATTR_CALL_ARGEXPR_FWD << "=\"" << ErrorLogger::toxml(callArgumentExpression) << '\"'
        << " " << ATTR_LOC_FILENAME << "=\"" << ErrorLogger::toxml(location.fileName) << '\"'
        << " " << ATTR_LOC_LINENR << "=\"" << location.lineNumber << '\"'
        << " " << ATTR_LOC_COLUMN << "=\"" << location.column << '\"'
        << " " << ATTR_OFFSET << "=\"" << offset << '\"'
        << " " << ATTR_ELEMENT_TYPE << "=\"" << elementType << '\"'
        << " " << ATTR_ELEMENT_SIZE << "=\"" << elementSize << '\"'
        << "/>\n";
    return out.str();
}

std::string CTU::toString(const std::list<CTU::FileInfo::ParameterForward> &parameterForwards)
{
    std::ostringstream ret;
    for (const CTU::FileInfo::ParameterForward &u : parameterForwards)
        ret << u.toString();
    return ret.str();
}

std::string CTU::FileInfo::ParameterArgument::toString() const
{
    std::ostringstream out;
    out << "    <parameter-argument"
        << " " << ATTR_KIND << "=\"" << (kind == Kind::buffer ? "buffer" : "integer") << '\"'
        << " " << ATTR_CALL_ID << "=\"" << ErrorLogger::toxml(callId) << '\"'
        << " " << ATTR_CALL_ARGNR << "=\"" << callArgNr << '\"'
        << " " << ATTR_CALL_FUNCNAME << "=\"" << ErrorLogger::toxml(callFunctionName) << '\"'
        << " " << ATTR_CALL_ARGEXPR_FWD << "=\"" << ErrorLogger::toxml(callArgumentExpression) << '\"'
        << " " << ATTR_LOC_FILENAME << "=\"" << ErrorLogger::toxml(location.fileName) << '\"'
        << " " << ATTR_LOC_LINENR << "=\"" << location.lineNumber << '\"'
        << " " << ATTR_LOC_COLUMN << "=\"" << location.column << '\"'
        << " " << ATTR_VALUE << "=\"" << value << '\"'
        << " " << ATTR_ELEMENT_TYPE << "=\"" << elementType << '\"'
        << " " << ATTR_ELEMENT_SIZE << "=\"" << elementSize << '\"'
        << "/>\n";
    return out.str();
}

std::string CTU::toString(const std::list<CTU::FileInfo::ParameterArgument> &parameterArguments)
{
    std::ostringstream ret;
    for (const CTU::FileInfo::ParameterArgument &u : parameterArguments)
        ret << u.toString();
    return ret.str();
}

CTU::FileInfo::CallBase::CallBase(const Tokenizer &tokenizer, const Token *callToken)
    : callId(getFunctionId(tokenizer, callToken->function()))
    , callFunctionName(callToken->next()->astOperand1()->expressionString())
    , location(CTU::FileInfo::Location(tokenizer, callToken))
{}

CTU::FileInfo::NestedCall::NestedCall(const Tokenizer &tokenizer, const Function *myFunction, const Token *callToken)
    : CallBase(tokenizer, callToken)
    , myId(getFunctionId(tokenizer, myFunction))
{}

static std::string readAttrString(const tinyxml2::XMLElement *e, const char *attr, bool *error)
{
    const char *value = e->Attribute(attr);
    if (!value && error)
        *error = true;
    return empty_if_null(value);
}

static long long readAttrInt(const tinyxml2::XMLElement *e, const char *attr, bool *error)
{
    int64_t value = 0;
    const bool err = (e->QueryInt64Attribute(attr, &value) != tinyxml2::XML_SUCCESS);
    if (error)
        *error = err;
    return value;
}

bool CTU::FileInfo::CallBase::loadBaseFromXml(const tinyxml2::XMLElement *xmlElement)
{
    bool error = false;
    callId = readAttrString(xmlElement, ATTR_CALL_ID, &error);
    callFunctionName = readAttrString(xmlElement, ATTR_CALL_FUNCNAME, &error);
    callArgNr = readAttrInt(xmlElement, ATTR_CALL_ARGNR, &error);
    location.fileName = readAttrString(xmlElement, ATTR_LOC_FILENAME, &error);
    location.lineNumber = readAttrInt(xmlElement, ATTR_LOC_LINENR, &error);
    location.column = readAttrInt(xmlElement, ATTR_LOC_COLUMN, &error);
    return !error;
}

bool CTU::FileInfo::FunctionCall::loadFromXml(const tinyxml2::XMLElement *xmlElement)
{
    if (!loadBaseFromXml(xmlElement))
        return false;
    bool error=false;
    callArgumentExpression = readAttrString(xmlElement, ATTR_CALL_ARGEXPR, &error);
    callValueType = static_cast<ValueFlow::Value::ValueType>(readAttrInt(xmlElement, ATTR_CALL_ARGVALUETYPE, &error));
    callArgValue.value = readAttrInt(xmlElement, ATTR_CALL_ARGVALUE, &error);
    const auto ufr = readAttrInt(xmlElement, ATTR_CALL_UNKNOWN_FUNCTION_RETURN, &error);
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange) - TODO: fix this - #13726
    callArgValue.unknownFunctionReturn = static_cast<ValueFlow::Value::UnknownFunctionReturn>(ufr>=0 && ufr <=0xff ? ufr : 0xff);
    const char *w = xmlElement->Attribute(ATTR_WARNING);
    warning = w && std::strcmp(w, "true") == 0;
    for (const tinyxml2::XMLElement *e2 = xmlElement->FirstChildElement(); !error && e2; e2 = e2->NextSiblingElement()) {
        if (std::strcmp(e2->Name(), "path") != 0)
            continue;
        std::string file = readAttrString(e2, ATTR_LOC_FILENAME, &error);
        std::string info = readAttrString(e2, ATTR_INFO, &error);
        const int line = readAttrInt(e2, ATTR_LOC_LINENR, &error);
        const int column = readAttrInt(e2, ATTR_LOC_COLUMN, &error);
        ErrorMessage::FileLocation loc(file, std::move(info), line, column);
        callValuePath.emplace_back(std::move(loc));
    }
    return !error;
}

bool CTU::FileInfo::NestedCall::loadFromXml(const tinyxml2::XMLElement *xmlElement)
{
    if (!loadBaseFromXml(xmlElement))
        return false;
    bool error = false;
    myId = readAttrString(xmlElement, ATTR_MY_ID, &error);
    myArgNr = readAttrInt(xmlElement, ATTR_MY_ARGNR, &error);
    return !error;
}

void CTU::FileInfo::loadFromXml(const tinyxml2::XMLElement *xmlElement)
{
    for (const tinyxml2::XMLElement *e = xmlElement->FirstChildElement(); e; e = e->NextSiblingElement()) {
        const char* name = e->Name();
        if (std::strcmp(name, "function-call") == 0) {
            FunctionCall functionCall;
            if (functionCall.loadFromXml(e))
                functionCalls.push_back(std::move(functionCall));
        } else if (std::strcmp(name, "nested-call") == 0) {
            NestedCall nestedCall;
            if (nestedCall.loadFromXml(e))
                nestedCalls.push_back(std::move(nestedCall));
        } else if (std::strcmp(name, "parameter-index-usage") == 0) {
            const std::list<ParameterIndexUsage> list = loadParameterIndexUsageListFromXml(e);
            parameterIndexUsages.insert(parameterIndexUsages.end(), list.cbegin(), list.cend());
        } else if (std::strcmp(name, "parameter-forwarding") == 0) {
            const std::list<ParameterForward> list = loadParameterForwardListFromXml(e);
            parameterForwards.insert(parameterForwards.end(), list.cbegin(), list.cend());
        } else if (std::strcmp(name, "parameter-arguments") == 0) {
            const std::list<ParameterArgument> list = loadParameterArgumentListFromXml(e);
            parameterArguments.insert(parameterArguments.end(), list.cbegin(), list.cend());
        }
    }
}

std::map<std::string, std::list<const CTU::FileInfo::CallBase *>> CTU::FileInfo::getCallsMap() const
{
    std::map<std::string, std::list<const CTU::FileInfo::CallBase *>> ret;
    for (const CTU::FileInfo::NestedCall &nc : nestedCalls)
        ret[nc.callId].push_back(&nc);
    for (const CTU::FileInfo::FunctionCall &fc : functionCalls)
        ret[fc.callId].push_back(&fc);
    return ret;
}

std::map<std::string, std::list<const CTU::FileInfo::ParameterForward *>> CTU::FileInfo::getParameterForwardsMap() const
{
    std::map<std::string, std::list<const ParameterForward *>> ret;
    for (const ParameterForward &fwd : parameterForwards)
        ret[fwd.callId].push_back(&fwd);
    return ret;
}

std::map<std::string, std::list<const CTU::FileInfo::ParameterArgument *>> CTU::FileInfo::getParameterArgumentsMap() const
{
    std::map<std::string, std::list<const ParameterArgument *>> ret;
    for (const ParameterArgument &arg : parameterArguments)
        ret[arg.callId].push_back(&arg);
    return ret;
}

std::list<CTU::FileInfo::UnsafeUsage> CTU::loadUnsafeUsageListFromXml(const tinyxml2::XMLElement *xmlElement)
{
    std::list<CTU::FileInfo::UnsafeUsage> ret;
    for (const tinyxml2::XMLElement *e = xmlElement->FirstChildElement(); e; e = e->NextSiblingElement()) {
        if (std::strcmp(e->Name(), "unsafe-usage") != 0)
            continue;
        bool error = false;
        FileInfo::UnsafeUsage unsafeUsage;
        unsafeUsage.myId = readAttrString(e, ATTR_MY_ID, &error);
        unsafeUsage.myArgNr = readAttrInt(e, ATTR_MY_ARGNR, &error);
        unsafeUsage.myArgumentName = readAttrString(e, ATTR_MY_ARGNAME, &error);
        unsafeUsage.location.fileName = readAttrString(e, ATTR_LOC_FILENAME, &error);
        unsafeUsage.location.lineNumber = readAttrInt(e, ATTR_LOC_LINENR, &error);
        unsafeUsage.location.column = readAttrInt(e, ATTR_LOC_COLUMN, &error);
        unsafeUsage.value = readAttrInt(e, ATTR_VALUE, &error);

        if (!error)
            ret.push_back(std::move(unsafeUsage));
    }
    return ret;
}

std::list<CTU::FileInfo::ParameterIndexUsage> CTU::loadParameterIndexUsageListFromXml(const tinyxml2::XMLElement *xmlElement)
{
    std::list<CTU::FileInfo::ParameterIndexUsage> ret;
    for (const tinyxml2::XMLElement *e = xmlElement->FirstChildElement(); e; e = e->NextSiblingElement()) {
        if (std::strcmp(e->Name(), "parameter-index") != 0)
            continue;
        bool error = false;
        FileInfo::ParameterIndexUsage usage;
        usage.myId = readAttrString(e, ATTR_MY_ID, &error);
        usage.ptrArgNr = readAttrInt(e, ATTR_MY_ARGNR, &error);
        usage.ptrArgumentName = readAttrString(e, ATTR_MY_ARGNAME, &error);
        usage.indexArgNr = readAttrInt(e, ATTR_INDEX_ARGNR, &error);
        usage.indexOffset = readAttrInt(e, ATTR_INDEX_OFFSET, &error);
        usage.elementType = readAttrInt(e, ATTR_ELEMENT_TYPE, &error);
        usage.elementSize = readAttrInt(e, ATTR_ELEMENT_SIZE, &error);
        usage.location.fileName = readAttrString(e, ATTR_LOC_FILENAME, &error);
        usage.location.lineNumber = readAttrInt(e, ATTR_LOC_LINENR, &error);
        usage.location.column = readAttrInt(e, ATTR_LOC_COLUMN, &error);

        if (!error && usage.ptrArgNr > 0 && usage.indexArgNr > 0 && usage.elementSize > 0)
            ret.push_back(std::move(usage));
    }
    return ret;
}

bool CTU::FileInfo::ParameterForward::loadFromXml(const tinyxml2::XMLElement *xmlElement)
{
    bool error = false;
    const std::string kindStr = readAttrString(xmlElement, ATTR_KIND, &error);
    if (kindStr == "pointer")
        kind = Kind::pointer;
    else if (kindStr == "integer")
        kind = Kind::integer;
    else
        return false;
    myId = readAttrString(xmlElement, ATTR_MY_ID, &error);
    myArgNr = readAttrInt(xmlElement, ATTR_MY_ARGNR, &error);
    callId = readAttrString(xmlElement, ATTR_CALL_ID, &error);
    callArgNr = readAttrInt(xmlElement, ATTR_CALL_ARGNR, &error);
    callFunctionName = readAttrString(xmlElement, ATTR_CALL_FUNCNAME, &error);
    callArgumentExpression = readAttrString(xmlElement, ATTR_CALL_ARGEXPR_FWD, &error);
    location.fileName = readAttrString(xmlElement, ATTR_LOC_FILENAME, &error);
    location.lineNumber = readAttrInt(xmlElement, ATTR_LOC_LINENR, &error);
    location.column = readAttrInt(xmlElement, ATTR_LOC_COLUMN, &error);
    offset = readAttrInt(xmlElement, ATTR_OFFSET, &error);
    elementType = readAttrInt(xmlElement, ATTR_ELEMENT_TYPE, &error);
    elementSize = readAttrInt(xmlElement, ATTR_ELEMENT_SIZE, &error);
    if (error || myArgNr <= 0 || callArgNr <= 0)
        return false;
    if (kind == Kind::pointer && elementSize <= 0)
        return false;
    return true;
}

std::list<CTU::FileInfo::ParameterForward> CTU::loadParameterForwardListFromXml(const tinyxml2::XMLElement *xmlElement)
{
    std::list<CTU::FileInfo::ParameterForward> ret;
    for (const tinyxml2::XMLElement *e = xmlElement->FirstChildElement(); e; e = e->NextSiblingElement()) {
        if (std::strcmp(e->Name(), "parameter-forward") != 0)
            continue;
        FileInfo::ParameterForward fwd;
        if (fwd.loadFromXml(e))
            ret.push_back(std::move(fwd));
    }
    return ret;
}

bool CTU::FileInfo::ParameterArgument::loadFromXml(const tinyxml2::XMLElement *xmlElement)
{
    bool error = false;
    const std::string kindStr = readAttrString(xmlElement, ATTR_KIND, &error);
    if (kindStr == "buffer")
        kind = Kind::buffer;
    else if (kindStr == "integer")
        kind = Kind::integer;
    else
        return false;
    callId = readAttrString(xmlElement, ATTR_CALL_ID, &error);
    callArgNr = readAttrInt(xmlElement, ATTR_CALL_ARGNR, &error);
    callFunctionName = readAttrString(xmlElement, ATTR_CALL_FUNCNAME, &error);
    callArgumentExpression = readAttrString(xmlElement, ATTR_CALL_ARGEXPR_FWD, &error);
    location.fileName = readAttrString(xmlElement, ATTR_LOC_FILENAME, &error);
    location.lineNumber = readAttrInt(xmlElement, ATTR_LOC_LINENR, &error);
    location.column = readAttrInt(xmlElement, ATTR_LOC_COLUMN, &error);
    value = readAttrInt(xmlElement, ATTR_VALUE, &error);
    elementType = readAttrInt(xmlElement, ATTR_ELEMENT_TYPE, &error);
    elementSize = readAttrInt(xmlElement, ATTR_ELEMENT_SIZE, &error);
    if (error || callArgNr <= 0)
        return false;
    if (kind == Kind::buffer && (elementSize <= 0 || value < 0))
        return false;
    return true;
}

std::list<CTU::FileInfo::ParameterArgument> CTU::loadParameterArgumentListFromXml(const tinyxml2::XMLElement *xmlElement)
{
    std::list<CTU::FileInfo::ParameterArgument> ret;
    for (const tinyxml2::XMLElement *e = xmlElement->FirstChildElement(); e; e = e->NextSiblingElement()) {
        if (std::strcmp(e->Name(), "parameter-argument") != 0)
            continue;
        FileInfo::ParameterArgument arg;
        if (arg.loadFromXml(e))
            ret.push_back(std::move(arg));
    }
    return ret;
}

static int isCallFunction(const Scope *scope, int argnr, const Token *&tok)
{
    const Variable * const argvar = scope->function->getArgumentVar(argnr);
    if (!argvar->isPointer())
        return -1;
    for (const Token *tok2 = scope->bodyStart; tok2 != scope->bodyEnd; tok2 = tok2->next()) {
        if (tok2->variable() != argvar)
            continue;
        if (!Token::Match(tok2->previous(), "[(,] %var% [,)]"))
            break;
        int argnr2 = 1;
        const Token *prev = tok2;
        while (prev && prev->str() != "(") {
            if (Token::Match(prev,"]|)"))
                prev = prev->link();
            else if (prev->str() == ",")
                ++argnr2;
            prev = prev->previous();
        }
        if (!prev || !Token::Match(prev->previous(), "%name% ("))
            break;
        if (!prev->astOperand1() || !prev->astOperand1()->function())
            break;
        tok = prev->previous();
        return argnr2;
    }
    return -1;
}


CTU::FileInfo *CTU::getFileInfo(const Tokenizer &tokenizer)
{
    const SymbolDatabase * const symbolDatabase = tokenizer.getSymbolDatabase();
    const Settings &settings = tokenizer.getSettings();

    auto *fileInfo = new FileInfo;

    fileInfo->parameterIndexUsages = getParameterIndexUsages(tokenizer, settings);
    fileInfo->parameterForwards = getParameterForwards(tokenizer, settings);
    fileInfo->parameterArguments = getParameterArguments(tokenizer, settings);

    // Parse all functions in TU
    for (const Scope &scope : symbolDatabase->scopeList) {
        if (!scope.isExecutable() || scope.type != ScopeType::eFunction || !scope.function)
            continue;
        const Function *const scopeFunction = scope.function;

        // source function calls
        for (const Token *tok = scope.bodyStart; tok != scope.bodyEnd; tok = tok->next()) {
            if (tok->str() != "(" || !tok->astOperand1() || !tok->astOperand2())
                continue;
            const Function* tokFunction = tok->astOperand1()->function();
            if (!tokFunction)
                continue;
            const std::vector<const Token *> args(getArguments(tok->previous()));
            for (int argnr = 0; argnr < args.size(); ++argnr) {
                const Token *argtok = args[argnr];
                if (!argtok)
                    continue;
                for (const ValueFlow::Value &value : argtok->values()) {
                    if ((!value.isIntValue() || value.intvalue != 0 || value.isInconclusive()) && !value.isBufferSizeValue())
                        continue;
                    // Skip impossible values since they cannot be represented
                    if (value.isImpossible())
                        continue;
                    FileInfo::FunctionCall functionCall;
                    functionCall.callValueType = value.valueType;
                    functionCall.callId = getFunctionId(tokenizer, tokFunction);
                    functionCall.callFunctionName = tok->astOperand1()->expressionString();
                    functionCall.location = FileInfo::Location(tokenizer,tok);
                    functionCall.callArgNr = argnr + 1;
                    functionCall.callArgumentExpression = argtok->expressionString();
                    functionCall.callArgValue = value;
                    functionCall.warning = !value.errorSeverity();
                    for (const ErrorPathItem &i : value.errorPath) {
                        const std::string& file = tokenizer.list.file(i.first);
                        const std::string& info = i.second;
                        const int line = i.first->linenr();
                        const int column = i.first->column();
                        ErrorMessage::FileLocation loc(file, info, line, column);
                        functionCall.callValuePath.push_back(std::move(loc));
                    }
                    fileInfo->functionCalls.push_back(std::move(functionCall));
                }
                // array
                if (argtok->variable() && argtok->variable()->isArray() && argtok->variable()->dimensions().size() == 1 && argtok->variable()->dimensionKnown(0)) {
                    FileInfo::FunctionCall functionCall;
                    functionCall.callValueType = ValueFlow::Value::ValueType::BUFFER_SIZE;
                    functionCall.callId = getFunctionId(tokenizer, tokFunction);
                    functionCall.callFunctionName = tok->astOperand1()->expressionString();
                    functionCall.location = FileInfo::Location(tokenizer, tok);
                    functionCall.callArgNr = argnr + 1;
                    functionCall.callArgumentExpression = argtok->expressionString();
                    const auto typeSize = argtok->valueType()->typeSize(tokenizer.getSettings().platform);
                    functionCall.callArgValue.value = typeSize > 0 ? argtok->variable()->dimension(0) * typeSize : -1;
                    functionCall.warning = false;
                    fileInfo->functionCalls.push_back(std::move(functionCall));
                }
                // &var => buffer
                if (argtok->isUnaryOp("&") && argtok->astOperand1()->variable() && argtok->astOperand1()->valueType() && !argtok->astOperand1()->variable()->isArray()) {
                    FileInfo::FunctionCall functionCall;
                    functionCall.callValueType = ValueFlow::Value::ValueType::BUFFER_SIZE;
                    functionCall.callId = getFunctionId(tokenizer, tokFunction);
                    functionCall.callFunctionName = tok->astOperand1()->expressionString();
                    functionCall.location = FileInfo::Location(tokenizer, tok);
                    functionCall.callArgNr = argnr + 1;
                    functionCall.callArgumentExpression = argtok->expressionString();
                    functionCall.callArgValue.value = argtok->astOperand1()->valueType()->typeSize(tokenizer.getSettings().platform);
                    functionCall.warning = false;
                    fileInfo->functionCalls.push_back(std::move(functionCall));
                }
                // pointer/reference to uninitialized data
                auto isAddressOfArg = [](const Token* argtok) -> const Token* {
                    if (!argtok->isUnaryOp("&"))
                        return nullptr;
                    argtok = argtok->astOperand1();
                    if (!argtok || !argtok->valueType() || argtok->valueType()->pointer != 0)
                        return nullptr;
                    return argtok;
                };
                auto isReferenceArg = [&](const Token* argtok) -> const Token* {
                    const Variable* argvar = tokFunction->getArgumentVar(argnr);
                    if (!argvar || !argvar->valueType() || argvar->valueType()->reference == Reference::None)
                        return nullptr;
                    return argtok;
                };
                const Token* addr = isAddressOfArg(argtok);
                argtok = addr ? addr : isReferenceArg(argtok);
                if (!argtok || argtok->values().size() != 1U)
                    continue;
                if (argtok->variable() && argtok->variable()->isClass())
                    continue;

                const ValueFlow::Value &v = argtok->values().front();
                if (v.valueType == ValueFlow::Value::ValueType::UNINIT && !v.isInconclusive()) {
                    FileInfo::FunctionCall functionCall;
                    functionCall.callValueType = ValueFlow::Value::ValueType::UNINIT;
                    functionCall.callId = getFunctionId(tokenizer, tokFunction);
                    functionCall.callFunctionName = tok->astOperand1()->expressionString();
                    functionCall.location = FileInfo::Location(tokenizer, tok);
                    functionCall.callArgNr = argnr + 1;
                    functionCall.callArgValue = v;
                    functionCall.callArgValue.value = 0;
                    functionCall.callArgumentExpression = argtok->expressionString();
                    functionCall.warning = false;
                    fileInfo->functionCalls.push_back(std::move(functionCall));
                    continue;
                }
            }
        }

        // Nested function calls
        for (int argnr = 0; argnr < scopeFunction->argCount(); ++argnr) {
            const Token *tok;
            const int argnr2 = isCallFunction(&scope, argnr, tok);
            if (argnr2 > 0) {
                FileInfo::NestedCall nestedCall(tokenizer, scopeFunction, tok);
                nestedCall.myArgNr = argnr + 1;
                nestedCall.callArgNr = argnr2;
                fileInfo->nestedCalls.push_back(std::move(nestedCall));
            }
        }
    }

    return fileInfo;
}

static std::vector<std::pair<const Token *, CTU::FileInfo::Value>> getUnsafeFunction(const Settings &settings, const Scope *scope, int argnr, bool (*isUnsafeUsage)(const Settings &settings, const Token *argtok, CTU::FileInfo::Value *value))
{
    std::vector<std::pair<const Token *, CTU::FileInfo::Value>> ret;
    const Variable * const argvar = scope->function->getArgumentVar(argnr);
    if (!argvar->isArrayOrPointer() && !argvar->isReference())
        return ret;
    for (const Token *tok2 = scope->bodyStart; tok2 != scope->bodyEnd; tok2 = tok2->next()) {
        if (Token::Match(tok2, ")|else {")) {
            tok2 = tok2->linkAt(1);
            if (Token::findmatch(tok2->link(), "return|throw", tok2))
                return ret;
            int indirect = 0;
            if (argvar->valueType())
                indirect = argvar->valueType()->pointer;
            if (isVariableChanged(tok2->link(), tok2, indirect, argvar->declarationId(), false, settings))
                return ret;
        }
        if (Token::Match(tok2, "%oror%|&&|?")) {
            tok2 = tok2->findExpressionStartEndTokens().second;
            continue;
        }
        if (tok2->variable() != argvar)
            continue;
        CTU::FileInfo::Value value;
        if (!isUnsafeUsage(settings, tok2, &value))
            return ret; // TODO: Is this a read? then continue..
        ret.emplace_back(tok2, value);
        return ret;
    }
    return ret;
}

std::list<CTU::FileInfo::UnsafeUsage> CTU::getUnsafeUsage(const Tokenizer &tokenizer, const Settings &settings, bool (*isUnsafeUsage)(const Settings &settings, const Token *argtok, CTU::FileInfo::Value *value))
{
    std::list<CTU::FileInfo::UnsafeUsage> unsafeUsage;

    // Parse all functions in TU
    const SymbolDatabase * const symbolDatabase = tokenizer.getSymbolDatabase();

    for (const Scope &scope : symbolDatabase->scopeList) {
        if (!scope.isExecutable() || scope.type != ScopeType::eFunction || !scope.function)
            continue;
        const Function *const function = scope.function;

        // "Unsafe" functions unconditionally reads data before it is written..
        for (int argnr = 0; argnr < function->argCount(); ++argnr) {
            for (const std::pair<const Token *, CTU::FileInfo::Value> &v : getUnsafeFunction(settings, &scope, argnr, isUnsafeUsage)) {
                const Token *tok = v.first;
                const MathLib::bigint val = v.second.value;
                unsafeUsage.emplace_back(CTU::getFunctionId(tokenizer, function), argnr+1, tok->str(), CTU::FileInfo::Location(tokenizer,tok), val);
            }
        }
    }

    return unsafeUsage;
}

namespace {
    /** Maximum magnitude of a constant offset we allow when synthesizing an index value. */
    constexpr MathLib::bigint MAX_INDEX_OFFSET = 1000000000LL;

    bool isSupportedElementType(const ValueType *vt, const Platform &platform)
    {
        if (!vt || vt->pointer != 1)
            return false;
        // Only char and int arrays (including their cv-qualified forms) are supported.
        if (vt->type != ValueType::Type::CHAR && vt->type != ValueType::Type::INT)
            return false;
        return vt->typeSize(platform) > 0;
    }

    struct IntParam {
        IntParam(const Variable *var, int argNr) : var(var), argNr(argNr) {}
        const Variable *var;
        int argNr;
    };

    struct PtrParam {
        PtrParam(const Variable *var, int argNr) : var(var), argNr(argNr) {}
        const Variable *var;
        int argNr;
    };

    /**
     * Try to express @p tok as <code>indexParam + constant</code> where indexParam is one of
     * the known int parameters. Only the forms i, i+k, k+i and i-k with a literal integer k
     * are accepted; anything else yields false.
     */
    bool matchIndexExpression(const Token *tok, const std::vector<IntParam> &intParams,
                              const Variable *&param, MathLib::bigint &constantOffset)
    {
        if (!tok)
            return false;
        auto findParam = [&](const Token *t) -> const Variable* {
            if (!t || t->variable() == nullptr)
                return nullptr;
            for (const IntParam &p : intParams) {
                if (t->variable() == p.var)
                    return p.var;
            }
            return nullptr;
        };

        if (const Variable *v = findParam(tok)) {
            param = v;
            constantOffset = 0;
            return true;
        }
        if (!tok->isBinaryOp() || (tok->str() != "+" && tok->str() != "-"))
            return false;
        const Token *op1 = tok->astOperand1();
        const Token *op2 = tok->astOperand2();
        if (!op1 || !op2)
            return false;

        // i + k / k + i / i - k
        const Variable *pv = findParam(op1);
        const Token *constTok = op2;
        if (!pv && tok->str() == "+") {
            pv = findParam(op2);
            constTok = op1;
        }
        if (!pv)
            return false;
        if (!constTok->isNumber() || !constTok->hasKnownIntValue())
            return false;
        const MathLib::bigint k = constTok->getKnownIntValue();
        if (k > MAX_INDEX_OFFSET || k < -MAX_INDEX_OFFSET)
            return false;
        MathLib::bigint off = tok->str() == "+" ? k : -k;
        if (off > MAX_INDEX_OFFSET || off < -MAX_INDEX_OFFSET)
            return false;
        param = pv;
        constantOffset = off;
        return true;
    }

    /**
     * Check that neither the pointer nor the index parameter is modified, has its address
     * taken, or is passed to another function before @p accessTok in the function body.
     * Only straight-line, unconditional code is accepted.
     */
    bool paramsUntouchedBefore(const Token *bodyStart, const Token *accessTok,
                               const Variable *ptrVar, const Variable *indexVar,
                               const Settings &settings)
    {
        for (const Token *tok = bodyStart; tok && tok != accessTok; tok = tok->next()) {
            if (tok->variable() != nullptr && (tok->variable() == ptrVar || tok->variable() == indexVar)) {
                const Token *parent = tok->astParent();
                // passed as an argument
                if (parent && Token::Match(parent, "[[(,]"))
                    return false;
                // address taken
                if (parent && parent->isUnaryOp("&"))
                    return false;
                // modified (assignment, increment/decrement, compound assignment)
                if (isVariableChanged(tok, 0, settings))
                    return false;
            }
        }
        return true;
    }

    bool isUnconditionalAccess(const Token *accessTok)
    {
        // Walk up to the statement and require that it is not inside a conditional or loop scope.
        const Scope *scope = accessTok->scope();
        while (scope && scope->type != ScopeType::eFunction) {
            if (scope->type == ScopeType::eIf || scope->type == ScopeType::eElse ||
                scope->type == ScopeType::eFor || scope->type == ScopeType::eWhile ||
                scope->type == ScopeType::eDo || scope->type == ScopeType::eSwitch ||
                scope->type == ScopeType::eCatch)
                return false;
            scope = scope->nestedIn;
        }
        // reject accesses inside a conditional expression or logical short-circuit
        for (const Token *t = accessTok; t; t = t->astParent()) {
            if (Token::Match(t->astParent(), "?|%oror%|%andand%"))
                return false;
            if (t->astParent() && t->astParent()->scope() && t->astParent()->scope()->type == ScopeType::eFunction)
                break;
        }
        return true;
    }

    /**
     * Return true if a conditional block (if/else) before @p stopTok contains a
     * return or throw. Such a construct makes later straight-line code conditional,
     * so the analysis conservatively gives up on it (the same rule the existing CTU
     * unsafe-usage extraction uses).
     */
    bool hasConditionalEarlyExit(const Token *bodyStart, const Token *stopTok)
    {
        for (const Token *tok = bodyStart; tok && tok != stopTok; tok = tok->next()) {
            if (!Token::Match(tok, ")|else {"))
                continue;
            const Token *blockStart = tok->next();
            if (!blockStart || blockStart->str() != "{")
                continue;
            const Token *blockEnd = blockStart->link();
            if (!blockEnd)
                continue;
            if (Token::findmatch(blockStart, "return|throw", blockEnd))
                return true;
        }
        return false;
    }
}

std::list<CTU::FileInfo::ParameterIndexUsage> CTU::getParameterIndexUsages(const Tokenizer &tokenizer, const Settings &settings)
{
    std::list<FileInfo::ParameterIndexUsage> ret;
    const SymbolDatabase *const symbolDatabase = tokenizer.getSymbolDatabase();

    for (const Scope &scope : symbolDatabase->scopeList) {
        if (scope.type != ScopeType::eFunction || !scope.function)
            continue;
        const Function *const function = scope.function;

        std::vector<IntParam> intParams;
        std::vector<PtrParam> ptrParams;
        for (int argnr = 0; argnr < function->argCount(); ++argnr) {
            const Variable *const argvar = function->getArgumentVar(argnr);
            if (!argvar || !argvar->valueType())
                continue;
            if (argvar->valueType()->reference != Reference::None)
                continue;
            if (argvar->valueType()->pointer == 0 && argvar->valueType()->type == ValueType::Type::INT && !argvar->isArray())
                intParams.push_back({argvar, argnr + 1});
            else if (isSupportedElementType(argvar->valueType(), settings.platform))
                ptrParams.push_back({argvar, argnr + 1});
        }
        if (intParams.empty() || ptrParams.empty())
            continue;

        for (const PtrParam &pp : ptrParams) {
            for (const Token *tok = scope.bodyStart; tok != scope.bodyEnd; tok = tok->next()) {
                if (tok->variable() != pp.var)
                    continue;
                if (!Token::Match(tok, "%var% [") || tok->astParent() != tok->next())
                    continue;
                const Token *const closeBracket = tok->linkAt(1);
                if (!closeBracket || Token::simpleMatch(closeBracket, "] ["))
                    continue;
                const Token *const idx = tok->next()->astOperand2();
                const Variable *indexParam = nullptr;
                MathLib::bigint constantOffset = 0;
                if (!matchIndexExpression(idx, intParams, indexParam, constantOffset))
                    continue;
                if (!isUnconditionalAccess(tok))
                    continue;
                if (hasConditionalEarlyExit(scope.bodyStart, tok))
                    continue;
                if (!paramsUntouchedBefore(scope.bodyStart, tok, pp.var, indexParam, settings))
                    continue;

                const MathLib::bigint elemSize = pp.var->valueType()->typeSize(settings.platform);
                if (elemSize <= 0)
                    continue;
                FileInfo::ParameterIndexUsage usage;
                usage.myId = CTU::getFunctionId(tokenizer, function);
                usage.ptrArgNr = pp.argNr;
                usage.ptrArgumentName = pp.var->name();
                usage.indexArgNr = 0;
                for (const IntParam &ip : intParams) {
                    if (ip.var == indexParam) {
                        usage.indexArgNr = ip.argNr;
                        break;
                    }
                }
                if (usage.indexArgNr == 0)
                    continue;
                usage.indexOffset = constantOffset;
                usage.elementType = static_cast<int>(pp.var->valueType()->type);
                usage.elementSize = elemSize;
                usage.location = FileInfo::Location(tokenizer, tok);
                ret.push_back(std::move(usage));
            }
        }
    }

    return ret;
}

namespace {
    /**
     * If @p arg is a plain reference to a function parameter (optionally with a constant
     * integer offset applied for int parameters), return that parameter in @p var and set
     * @p offset. Otherwise return false.
     */
    bool matchForwardedParameter(const Token *arg, const std::vector<const Variable *> &intParams,
                                 const Variable *&var, MathLib::bigint &offset)
    {
        if (!arg)
            return false;
        if (arg->variable()) {
            if (std::find(intParams.cbegin(), intParams.cend(), arg->variable()) != intParams.cend()) {
                var = arg->variable();
                offset = 0;
                return true;
            }
            return false;
        }
        if (!arg->isBinaryOp() || (arg->str() != "+" && arg->str() != "-"))
            return false;
        const Token *op1 = arg->astOperand1();
        const Token *op2 = arg->astOperand2();
        if (!op1 || !op2)
            return false;
        const Token *varTok = op1;
        const Token *constTok = op2;
        if (!varTok->variable() && arg->str() == "+") {
            varTok = op2;
            constTok = op1;
        }
        if (!varTok->variable() || !constTok->isNumber() || !constTok->hasKnownIntValue())
            return false;
        if (std::find(intParams.cbegin(), intParams.cend(), varTok->variable()) == intParams.cend())
            return false;
        const MathLib::bigint k = constTok->getKnownIntValue();
        if (k > MAX_INDEX_OFFSET || k < -MAX_INDEX_OFFSET)
            return false;
        offset = arg->str() == "+" ? k : -k;
        if (offset > MAX_INDEX_OFFSET || offset < -MAX_INDEX_OFFSET)
            return false;
        var = varTok->variable();
        return true;
    }
}

std::list<CTU::FileInfo::ParameterForward> CTU::getParameterForwards(const Tokenizer &tokenizer, const Settings &settings)
{
    std::list<FileInfo::ParameterForward> ret;
    const SymbolDatabase *const symbolDatabase = tokenizer.getSymbolDatabase();

    for (const Scope &scope : symbolDatabase->scopeList) {
        if (scope.type != ScopeType::eFunction || !scope.function)
            continue;
        const Function *const function = scope.function;

        std::vector<const Variable *> ptrParams;
        std::vector<const Variable *> intParams;
        for (int argnr = 0; argnr < function->argCount(); ++argnr) {
            const Variable *const argvar = function->getArgumentVar(argnr);
            if (!argvar || !argvar->valueType())
                continue;
            if (argvar->valueType()->reference != Reference::None)
                continue;
            if (argvar->valueType()->pointer == 0 && argvar->valueType()->type == ValueType::Type::INT && !argvar->isArray())
                intParams.push_back(argvar);
            else if (isSupportedElementType(argvar->valueType(), settings.platform))
                ptrParams.push_back(argvar);
        }
        if (intParams.empty() && ptrParams.empty())
            continue;

        for (const Token *tok = scope.bodyStart; tok != scope.bodyEnd; tok = tok->next()) {
            if (tok->str() != "(" || !tok->astOperand1() || !tok->astOperand2())
                continue;
            const Function *const tokFunction = tok->astOperand1()->function();
            if (!tokFunction)
                continue;
            const std::vector<const Token *> args = getArguments(tok->previous());
            const std::string callId = CTU::getFunctionId(tokenizer, tokFunction);
            const std::string funcName = tok->astOperand1()->expressionString();
            for (int argnr = 0; argnr < static_cast<int>(args.size()); ++argnr) {
                const Token *const argtok = args[argnr];
                if (!argtok)
                    continue;
                // pointer forward: plain parameter passed on unchanged
                if (argtok->variable() && std::find(ptrParams.cbegin(), ptrParams.cend(), argtok->variable()) != ptrParams.cend()) {
                    if (!isUnconditionalAccess(argtok))
                        continue;
                    if (hasConditionalEarlyExit(scope.bodyStart, argtok))
                        continue;
                    const Variable *const argvar = argtok->variable();
                    if (!paramsUntouchedBefore(scope.bodyStart, argtok, argvar, argvar, settings))
                        continue;
                    int myArgNr = 0;
                    for (int i = 0; i < function->argCount(); ++i) {
                        if (function->getArgumentVar(i) == argvar) {
                            myArgNr = i + 1;
                            break;
                        }
                    }
                    if (myArgNr == 0)
                        continue;
                    int type = 0;
                    MathLib::bigint elemSize = 0;
                    if (argvar->valueType()) {
                        type = static_cast<int>(argvar->valueType()->type);
                        elemSize = argvar->valueType()->typeSize(settings.platform);
                    }
                    if (elemSize <= 0)
                        continue;
                    FileInfo::ParameterForward fwd(FileInfo::ParameterForward::Kind::pointer,
                                                   CTU::getFunctionId(tokenizer, function), myArgNr,
                                                   callId, argnr + 1, funcName, argtok->expressionString(),
                                                   FileInfo::Location(tokenizer, tok), 0, type, elemSize);
                    ret.push_back(std::move(fwd));
                    continue;
                }
                // integer forward: parameter + constant
                const Variable *intVar = nullptr;
                MathLib::bigint offset = 0;
                if (!matchForwardedParameter(argtok, intParams, intVar, offset))
                    continue;
                if (!isUnconditionalAccess(argtok))
                    continue;
                if (hasConditionalEarlyExit(scope.bodyStart, argtok))
                    continue;
                if (!paramsUntouchedBefore(scope.bodyStart, argtok, intVar, intVar, settings))
                    continue;
                int myArgNr = 0;
                for (int i = 0; i < function->argCount(); ++i) {
                    if (function->getArgumentVar(i) == intVar) {
                        myArgNr = i + 1;
                        break;
                    }
                }
                if (myArgNr == 0)
                    continue;
                FileInfo::ParameterForward fwd(FileInfo::ParameterForward::Kind::integer,
                                               CTU::getFunctionId(tokenizer, function), myArgNr,
                                               callId, argnr + 1, funcName, argtok->expressionString(),
                                               FileInfo::Location(tokenizer, tok), offset, 0, 0);
                ret.push_back(std::move(fwd));
            }
        }
    }

    return ret;
}

std::list<CTU::FileInfo::ParameterArgument> CTU::getParameterArguments(const Tokenizer &tokenizer, const Settings &settings)
{
    std::list<FileInfo::ParameterArgument> ret;
    const SymbolDatabase *const symbolDatabase = tokenizer.getSymbolDatabase();

    for (const Scope &scope : symbolDatabase->scopeList) {
        if (scope.type != ScopeType::eFunction || !scope.function)
            continue;

        for (const Token *tok = scope.bodyStart; tok != scope.bodyEnd; tok = tok->next()) {
            if (tok->str() != "(" || !tok->astOperand1() || !tok->astOperand2())
                continue;
            const Function *const tokFunction = tok->astOperand1()->function();
            if (!tokFunction)
                continue;
            const std::vector<const Token *> args = getArguments(tok->previous());
            const std::string callId = CTU::getFunctionId(tokenizer, tokFunction);
            const std::string funcName = tok->astOperand1()->expressionString();
            for (int argnr = 0; argnr < static_cast<int>(args.size()); ++argnr) {
                const Token *const argtok = args[argnr];
                if (!argtok)
                    continue;
                if (!isUnconditionalAccess(argtok))
                    continue;
                // array argument with known single dimension
                if (argtok->variable() && argtok->variable()->isArray() && argtok->variable()->dimensions().size() == 1 &&
                    argtok->variable()->dimensionKnown(0) && argtok->valueType() && argtok->valueType()->pointer == 1) {
                    if (argtok->valueType()->type != ValueType::Type::CHAR && argtok->valueType()->type != ValueType::Type::INT)
                        continue;
                    const MathLib::bigint elemSize = argtok->valueType()->typeSize(settings.platform);
                    if (elemSize <= 0)
                        continue;
                    const MathLib::bigint sizeBytes = argtok->variable()->dimension(0) * elemSize;
                    FileInfo::ParameterArgument arg(FileInfo::ParameterArgument::Kind::buffer,
                                                    callId, argnr + 1, funcName, argtok->expressionString(),
                                                    FileInfo::Location(tokenizer, tok), sizeBytes,
                                                    static_cast<int>(argtok->valueType()->type), elemSize);
                    ret.push_back(std::move(arg));
                    continue;
                }
                // known integer argument
                if (argtok->hasKnownIntValue() && argtok->valueType() && argtok->valueType()->pointer == 0 &&
                    argtok->valueType()->type == ValueType::Type::INT) {
                    const ValueFlow::Value *v = argtok->getKnownValue(ValueFlow::Value::ValueType::INT);
                    if (!v || v->isImpossible() || v->isInconclusive())
                        continue;
                    FileInfo::ParameterArgument arg(FileInfo::ParameterArgument::Kind::integer,
                                                    callId, argnr + 1, funcName, argtok->expressionString(),
                                                    FileInfo::Location(tokenizer, tok), v->intvalue, 0, 0);
                    ret.push_back(std::move(arg));
                }
            }
        }
    }

    return ret;
}

static bool findPath(const std::string &callId,
                     nonneg int callArgNr,
                     MathLib::bigint unsafeValue,
                     CTU::FileInfo::InvalidValueType invalidValue,
                     const std::map<std::string, std::list<const CTU::FileInfo::CallBase *>> &callsMap,
                     const CTU::FileInfo::CallBase *path[10],
                     int index,
                     bool warning,
                     int maxCtuDepth)
{
    if (index >= maxCtuDepth)
        return false; // TODO: add bailout message?

    const auto it = utils::as_const(callsMap).find(callId);
    if (it == callsMap.end())
        return false;

    for (const CTU::FileInfo::CallBase *c : it->second) {
        if (c->callArgNr != callArgNr)
            continue;

        const auto *functionCall = dynamic_cast<const CTU::FileInfo::FunctionCall *>(c);
        if (functionCall) {
            if (!warning && functionCall->warning)
                continue;
            if (!warning && functionCall->callArgValue.unknownFunctionReturn != ValueFlow::Value::UnknownFunctionReturn::no)
                continue;
            switch (invalidValue) {
            case CTU::FileInfo::InvalidValueType::null:
                if (functionCall->callValueType != ValueFlow::Value::ValueType::INT || functionCall->callArgValue.value != 0)
                    continue;
                break;
            case CTU::FileInfo::InvalidValueType::uninit:
                if (functionCall->callValueType != ValueFlow::Value::ValueType::UNINIT)
                    continue;
                break;
            case CTU::FileInfo::InvalidValueType::bufferOverflow:
                if (functionCall->callValueType != ValueFlow::Value::ValueType::BUFFER_SIZE)
                    continue;
                if (unsafeValue < 0 || (unsafeValue >= functionCall->callArgValue.value && functionCall->callArgValue.value >= 0))
                    break;
                continue;
            }
            path[index] = functionCall;
            return true;
        }

        const auto *nestedCall = dynamic_cast<const CTU::FileInfo::NestedCall *>(c);
        if (!nestedCall)
            continue;

        if (findPath(nestedCall->myId, nestedCall->myArgNr, unsafeValue, invalidValue, callsMap, path, index + 1, warning, maxCtuDepth)) {
            path[index] = nestedCall;
            return true;
        }
    }

    return false;
}

std::list<ErrorMessage::FileLocation> CTU::FileInfo::getErrorPath(InvalidValueType invalidValue,
                                                                  const CTU::FileInfo::UnsafeUsage &unsafeUsage,
                                                                  const std::map<std::string, std::list<const CTU::FileInfo::CallBase *>> &callsMap,
                                                                  const char info[],
                                                                  const FunctionCall ** const functionCallPtr,
                                                                  bool warning,
                                                                  int maxCtuDepth,
                                                                  ValueFlow::Value::UnknownFunctionReturn *unknownFunctionReturn)
{
    const CTU::FileInfo::CallBase *path[10] = {nullptr};

    if (!findPath(unsafeUsage.myId, unsafeUsage.myArgNr, unsafeUsage.value, invalidValue, callsMap, path, 0, warning, maxCtuDepth))
        return {};

    if (unknownFunctionReturn && path[0]) {
        const auto* functionCall = dynamic_cast<const CTU::FileInfo::FunctionCall *>(path[0]);
        if (functionCall)
            *unknownFunctionReturn = functionCall->callArgValue.unknownFunctionReturn;
    }

    std::list<ErrorMessage::FileLocation> locationList;

    const std::string value1 = (invalidValue == InvalidValueType::null) ? "null" : "uninitialized";

    for (int index = 9; index >= 0; index--) {
        if (!path[index])
            continue;

        const auto *functionCall = dynamic_cast<const CTU::FileInfo::FunctionCall *>(path[index]);

        if (functionCall) {
            if (functionCallPtr)
                *functionCallPtr = functionCall;
            std::copy(functionCall->callValuePath.cbegin(), functionCall->callValuePath.cend(), std::back_inserter(locationList));
        }

        std::string info_s = "Calling function " + path[index]->callFunctionName + ", " + std::to_string(path[index]->callArgNr) + getOrdinalText(path[index]->callArgNr) + " argument is " + value1;
        ErrorMessage::FileLocation fileLoc(path[index]->location.fileName, std::move(info_s), path[index]->location.lineNumber, path[index]->location.column);
        locationList.push_back(std::move(fileLoc));
    }

    std::string info_s = replaceStr(info, "ARG", unsafeUsage.myArgumentName);
    ErrorMessage::FileLocation fileLoc2(unsafeUsage.location.fileName, std::move(info_s), unsafeUsage.location.lineNumber, unsafeUsage.location.column);
    locationList.push_back(std::move(fileLoc2));

    return locationList;
}
