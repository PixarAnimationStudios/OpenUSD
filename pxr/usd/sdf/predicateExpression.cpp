//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/usd/sdf/predicateExpression.h"

#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/enum.h"
#include "pxr/base/vt/value.h"

#include "fileIO_Common.h"
#include "predicateExpressionParser.h"

#include <functional>
#include <iterator>
#include <memory>

PXR_NAMESPACE_OPEN_SCOPE

TF_REGISTRY_FUNCTION(TfEnum)
{
    // SdfPredicateExpression::FnCall::Kind
    TF_ADD_ENUM_NAME(SdfPredicateExpression::FnCall::BareCall);
    TF_ADD_ENUM_NAME(SdfPredicateExpression::FnCall::ColonCall);
    TF_ADD_ENUM_NAME(SdfPredicateExpression::FnCall::ParenCall);

    // SdfPredicateExpression::Op
    TF_ADD_ENUM_NAME(SdfPredicateExpression::Call);
    TF_ADD_ENUM_NAME(SdfPredicateExpression::Not);
    TF_ADD_ENUM_NAME(SdfPredicateExpression::ImpliedAnd);
    TF_ADD_ENUM_NAME(SdfPredicateExpression::And);
    TF_ADD_ENUM_NAME(SdfPredicateExpression::Or);
}

SdfPredicateExpression
SdfPredicateExpression::MakeNot(SdfPredicateExpression &&right)
{
    // Move over the ops and calls, then push back 'Not'.
    SdfPredicateExpression ret;
    ret._ops = std::move(right._ops);
    ret._calls = std::move(right._calls);
    ret._ops.push_back(Not);
    return ret;
}

SdfPredicateExpression
SdfPredicateExpression::MakeOp(
    Op op, SdfPredicateExpression left, SdfPredicateExpression right)
{
    // Move the left ops and calls, append the right ones, then push back this
    // new op.
    SdfPredicateExpression ret;
    ret._ops = std::move(left._ops);
    ret._ops.insert(ret._ops.end(), right._ops.begin(), right._ops.end());
    ret._ops.push_back(op);
    ret._calls = std::move(left._calls);
    ret._calls.insert(ret._calls.end(),
                      make_move_iterator(right._calls.begin()),
                      make_move_iterator(right._calls.end()));
    return ret;
}

SdfPredicateExpression
SdfPredicateExpression::MakeCall(FnCall &&call)
{
    /// Just push back a 'Call' op and the call itself.
    SdfPredicateExpression ret;
    ret._ops.push_back(Call);
    ret._calls.push_back(std::move(call));
    return ret;
}

void
SdfPredicateExpression::WalkWithOpStack(
    TfFunctionRef<void (std::vector<std::pair<Op, int>> const &)> logic,
    TfFunctionRef<void (FnCall const &)> call) const
{
    // Do nothing if this is the empty expression.
    if (IsEmpty()) {
        return;
    }

    // Operations are stored in postfix order.  A binary operation's right
    // operand ends just before it, and its left operand ends just before the
    // right operand begins, so record where each subexpression begins.
    std::vector<size_t> begins(_ops.size());
    for (size_t i = 0; i != _ops.size(); ++i) {
        switch (_ops[i]) {
        case Call:
            begins[i] = i;
            break;
        case Not:
            begins[i] = begins[i-1];
            break;
        default:
            begins[i] = begins[begins[i-1]-1];
            break;
        }
    }

    // Calls are stored in forward order.
    using CallIter = std::vector<FnCall>::const_iterator;
    CallIter curCall = _calls.begin();

    // A stack of ops and indexes tracks where we are in the expression.  The
    // indexes delimit the operands while processing an operation:
    //
    // index ----->    0     1      2
    // operation -> And(<lhs>, <rhs>)
    //
    // A parallel stack holds each operation's position in _ops.
    std::vector<std::pair<Op, int>> stack {1, {_ops.back(), 0}};
    std::vector<size_t> positions {1, _ops.size() - 1};

    while (!stack.empty()) {
        Op stackOp = stack.back().first;
        int &operandIndex = stack.back().second;
        int operandIndexEnd = 0;

        // Invoke 'call' for Call operations, otherwise 'logic'.
        if (stackOp == Call) {
            call(*curCall++);
        } else {
            logic(stack);
            ++operandIndex;
            operandIndexEnd = stackOp == Not ? 2 : 3; // only 'not' is unary.
        }

        // If we've reached the end of an operation, pop it from the stack,
        // otherwise push the next operand on.
        if (operandIndex == operandIndexEnd) {
            stack.pop_back();
            positions.pop_back();
        }
        else {
            const size_t pos = positions.back();
            const size_t operandPos =
                (stackOp != Not && operandIndex == 1)
                ? begins[pos-1] - 1 : pos - 1;
            stack.emplace_back(_ops[operandPos], 0);
            positions.push_back(operandPos);
        }
    }
}

void
SdfPredicateExpression::Walk(
    TfFunctionRef<void (Op, int)> logic,
    TfFunctionRef<void (FnCall const &)> call) const
{
    auto adaptLogic = [&logic](std::vector<std::pair<Op, int>> const &stack) {
        return logic(stack.back().first, stack.back().second);
    };
    return WalkWithOpStack(adaptLogic, call);
}

std::string
SdfPredicateExpression::GetText() const
{
    std::string result;
    if (IsEmpty()) {
        return result;
    }

    auto opName = [](Op k) {
        switch (k) {
        case Not: return "not ";
        case ImpliedAnd: return " ";
        case And: return " and ";
        case Or: return " or ";
        default: break;
        };
        return "<unknown>";
    };

    // Where the last call printed as just its name ended, and where the left
    // operand of each ImpliedAnd on the stack began, by stack depth.
    size_t nameOnlyEnd = std::string::npos;
    std::vector<size_t> leftBegins;

    auto printLogic = [&opName, &result, &nameOnlyEnd, &leftBegins](
        std::vector<std::pair<Op, int>> const &stack) {

        const Op op = stack.back().first;
        const int argIndex = stack.back().second;
        
        // Parenthesize this subexpression if we have a parent op, and either:
        // - the parent op has a stronger precedence than this op
        // - the parent op has the same precedence as this op, and this op is
        //   the right-hand-side of the parent op.
        bool parenthesize = false;
        Op parentOp = op;
        if (stack.size() >= 2 /* has a parent op */) {
            int parentIndex;
            std::tie(parentOp, parentIndex) = stack[stack.size()-2];
            parenthesize =
                parentOp < op || (parentOp == op && parentIndex == 2);
        }

        if (parenthesize && argIndex == 0) {
            // A parenthesized right operand of ImpliedAnd whose left operand
            // ends with a call printed as just its name would parse as a paren
            // call: "a (b c)" is a(b c).  Group the left operand, as
            // "(a) (b c)".  Grouping just the name would not do, since the
            // new '(' could follow another name, as in "not a (a) (b c)".
            if (parentOp == ImpliedAnd && nameOnlyEnd != std::string::npos &&
                nameOnlyEnd + 1 == result.size()) {
                result.insert(nameOnlyEnd, 1, ')');
                result.insert(leftBegins[stack.size()-2], 1, '(');
                nameOnlyEnd = std::string::npos;
            }
            result += '(';
        }
        if (op == ImpliedAnd && argIndex == 0) {
            leftBegins.resize(stack.size());
            leftBegins.back() = result.size();
        }
        if (op == Not ? argIndex == 0 : argIndex == 1) {
            result += opName(op);
        }
        if (parenthesize && (op == Not ? argIndex == 1 : argIndex == 2)) {
            result += ')';
        }                
    };

    auto printCall = [&result, &nameOnlyEnd](FnCall const &call) {
        const size_t begin = result.size();
        result += call.funcName;
        switch (call.kind) {
        case FnCall::BareCall: break;
        case FnCall::ColonCall: {
            std::vector<std::string> argStrs;
            for (auto const &arg: call.args) {
                argStrs.push_back(
                    Sdf_FileIOUtility::StringFromVtValue(arg.value));
            }
            if (!argStrs.empty()) {
                result += ":" + TfStringJoin(argStrs, ",");
            }
        } break;
        case FnCall::ParenCall: {
            std::vector<std::string> argStrs;
            for (auto const &arg: call.args) {
                argStrs.push_back(
                    TfStringPrintf(
                        "%s%s%s",
                        arg.argName.empty() ? "" : arg.argName.c_str(),
                        arg.argName.empty() ? "" : "=",
                        Sdf_FileIOUtility
                        ::StringFromVtValue(arg.value).c_str()));
            }
            result += "(";
            if (!argStrs.empty()) {
                result += TfStringJoin(argStrs, ", ");
            }
            result += ")";
        } break;
        };
        if (result.size() == begin + call.funcName.size()) {
            nameOnlyEnd = result.size();
        }
    };
    
    WalkWithOpStack(printLogic, printCall);
    
    return result;
}

std::ostream &
operator<<(std::ostream &out, SdfPredicateExpression const &expr)
{
    return out << expr.GetText();
}

SdfPredicateExpression::SdfPredicateExpression(
    std::string const &input, std::string const &context)
{
    using namespace PXR_PEGTL_NAMESPACE;

    try {
        SdfPredicateExprBuilder builder;
        // Uncomment the 'tracer' bit below for debugging.
        parse<must<SdfPredicateExpressionParser::PredExpr,
                   SdfPredicateExpressionParser::PredExprEnd>,
              SdfPredicateExpressionParser::PredAction,
              SdfPredicateExpressionParser::Errors>(
                  string_input<> {
                      input, context.empty() ? "<input>" : context.c_str()
                  }, builder);
        *this = builder.Finish();
    }
    catch (parse_error const &err) {
        // Failed to parse -- make an error msg.
        std::string location;
        auto const &positions = err.positions();
        if (!positions.empty()) {
            // column is 1-based
            const size_t col = positions.front().column;
            const size_t idx = col - 1;
            if (col >= 1 && idx < input.size()) {
                location = TfStringPrintf(
                    " at character %zu ('%c')", col, input[idx]);
            }
            else {
                location = TfStringPrintf(" at character %zu", col);
            }
            std::string errMsg = TfStringPrintf(
                "Ill-formed predicate expression '%s'%s: %s",
                input.c_str(), location.c_str(),
                std::string(err.message()).c_str());
            _parseError = std::move(errMsg);
        }
        else {
            _parseError = TfStringPrintf(
                "Ill-formed predicate expression '%s'", input.c_str());
        }
    }
}

PXR_NAMESPACE_CLOSE_SCOPE
