//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/usd/sdf/predicateExpression.h"
#include "pxr/usd/sdf/pathExpression.h"
#include "pxr/usd/sdf/pathPatternParser.h"

#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/type.h"
#include "pxr/base/vt/array.h"
#include "pxr/base/vt/arrayEdit.h"
#include "pxr/base/vt/value.h"
#include "pxr/base/vt/valueComposeOver.h"

#include "predicateExpressionParser.h"

#include <memory>

PXR_NAMESPACE_OPEN_SCOPE

TF_REGISTRY_FUNCTION(TfEnum)
{
    // SdfPathExpression::Op
    TF_ADD_ENUM_NAME(SdfPathExpression::Complement);
    TF_ADD_ENUM_NAME(SdfPathExpression::ImpliedUnion);
    TF_ADD_ENUM_NAME(SdfPathExpression::Union);
    TF_ADD_ENUM_NAME(SdfPathExpression::Intersection);
    TF_ADD_ENUM_NAME(SdfPathExpression::Difference);
    TF_ADD_ENUM_NAME(SdfPathExpression::ExpressionRef);
    TF_ADD_ENUM_NAME(SdfPathExpression::Pattern);
}

TF_REGISTRY_FUNCTION(TfType)
{
    TfType::Define<SdfPathExpression>();
    TfType::Define<VtArray<SdfPathExpression>>();
    TfType::Define<VtArrayEdit<SdfPathExpression>>();
}

TF_REGISTRY_FUNCTION(VtValue)
{
    VtRegisterComposeOver(
        +[](SdfPathExpression const &strong, SdfPathExpression const &weak) {
            return strong.ComposeOver(weak);
        });
    // Finalizing a path expression composes over Nothing() to remove any
    // remaining `%_` references.
    VtRegisterComposeOver(
        +[](SdfPathExpression const &strong, VtBackgroundType const &) {
            return strong.ComposeOver(SdfPathExpression::Nothing());
        });

    VtRegisterArrayEditComposeOver<SdfPathExpression>();
}

SdfPathExpression::ExpressionReference const &
SdfPathExpression::ExpressionReference::Weaker()
{
    static ExpressionReference *theWeaker =
        new ExpressionReference { SdfPath(), "_" };
    return *theWeaker;
}

// Builds an expression in postfix order directly into the result's storage.
// Each finished operand occupies the tails of the storage vectors, so applying
// an operation only appends or truncates, never moving its operands.  Nothing
// and Everything operands are tracked as flags instead of being stored, since
// every operation folds them away: they can only be a whole result.
class Sdf_PathExpressionBuilder
{
    using Expr = SdfPathExpression;
    using Op = Expr::Op;

public:
    void PushNothing() {
        _stack.push_back(_Mark(_Nothing));
    }

    void PushAtom(Expr::ExpressionReference &&ref) {
        _stack.push_back(_Mark(_Stored));
        _expr._ops.push_back(Expr::ExpressionRef);
        _expr._refs.push_back(std::move(ref));
    }

    void PushAtom(Expr::PathPattern &&pattern) {
        if (pattern == SdfPathPattern::Everything()) {
            _stack.push_back(_Mark(_Everything));
            return;
        }
        _stack.push_back(_Mark(_Stored));
        _expr._ops.push_back(Expr::Pattern);
        _expr._patterns.push_back(std::move(pattern));
    }

    template <class ExprArg>
    void Push(ExprArg &&expr) {
        // An empty expression with a parse error is treated as Nothing.
        if (expr.IsEmpty()) {
            PushNothing();
            return;
        }
        if (expr == Expr::Everything()) {
            _stack.push_back(_Mark(_Everything));
            return;
        }
        _stack.push_back(_Mark(_Stored));
        if (_expr._ops.empty() && _expr._refs.empty() &&
            _expr._patterns.empty()) {
            // Adopt the storage, which keeps its capacity.
            _expr = std::forward<ExprArg>(expr);
            return;
        }
        _Append(_expr._ops, std::forward<ExprArg>(expr)._ops);
        _Append(_expr._refs, std::forward<ExprArg>(expr)._refs);
        _Append(_expr._patterns, std::forward<ExprArg>(expr)._patterns);
    }

    // Replace the top operand with its complement.
    void Complement() {
        _Complement(_stack.back());
    }

    // Replace the top two operands with the result of the binary \p op.
    void Apply(Op op) {
        // Flagged operands store nothing, so when either operand is flagged,
        // the other's storage is last in the vectors even after popping
        // 'right', as _Complement and _Truncate require.
        _Operand right = _stack.back();
        _stack.pop_back();
        _Operand &left = _stack.back();

        // With a Nothing or Everything operand, transform A - B into A & ~B.
        // This makes all cases commutative.
        if (op == Expr::Difference &&
            (left.kind != _Stored || right.kind != _Stored)) {
            op = Expr::Intersection;
            _Complement(right);
        }
        const bool isect = op == Expr::Intersection;

        // A flagged operand's storage is empty, so when the result is the
        // other operand, its storage is already in place.
        if (left.kind == _Nothing) {
            if (isect) {
                _Truncate(right);
            }
            else {
                left = right;
            }
        }
        else if (right.kind == _Nothing) {
            if (isect) {
                _Truncate(left);
                left.kind = _Nothing;
            }
        }
        else if (left.kind == _Everything) {
            if (isect) {
                left = right;
            }
            else {
                _Truncate(right);
            }
        }
        else if (right.kind == _Everything) {
            if (!isect) {
                _Truncate(left);
                left.kind = _Everything;
            }
        }
        else {
            _expr._ops.push_back(op);
        }
    }

    // Apply operations as directed by SdfPathExpression::Walk()'s logic
    // callback.
    void WalkLogic(Op op, int argIndex) {
        if (op == Expr::Complement) {
            if (argIndex == 1) {
                Complement();
            }
        }
        else if (argIndex == 2) {
            Apply(op);
        }
    }

    // Return the single remaining operand and reset this builder.
    Expr Finish() {
        TF_DEV_AXIOM(_stack.size() <= 1);
        const _Kind kind = _stack.empty() ? _Nothing : _stack.back().kind;
        _stack.clear();
        Expr ret = std::move(_expr);
        _expr = Expr {};
        if (kind == _Nothing) {
            return {};
        }
        if (kind == _Everything) {
            return Expr::Everything();
        }
        return ret;
    }

private:
    enum _Kind { _Nothing, _Everything, _Stored };

    // An operand's kind and where its storage begins.  A stored operand's
    // storage extends to the ends of the vectors until another operand is
    // pushed.
    struct _Operand {
        size_t ops, refs, patterns;
        _Kind kind;
    };

    _Operand _Mark(_Kind kind) const {
        return { _expr._ops.size(), _expr._refs.size(),
                 _expr._patterns.size(), kind };
    }

    // Discard the storage of \p operand, whose storage must be last in the
    // vectors.
    void _Truncate(_Operand const &operand) {
        _expr._ops.resize(operand.ops);
        _expr._refs.erase(_expr._refs.begin() + operand.refs,
                          _expr._refs.end());
        _expr._patterns.erase(_expr._patterns.begin() + operand.patterns,
                              _expr._patterns.end());
    }

    // Complement \p operand, whose storage must be last in the vectors.
    void _Complement(_Operand &operand) {
        if (operand.kind == _Nothing) {
            operand.kind = _Everything;
        }
        else if (operand.kind == _Everything) {
            operand.kind = _Nothing;
        }
        // Complement of complement cancels.
        else if (_expr._ops.back() == Expr::Complement) {
            _expr._ops.pop_back();
        }
        else {
            _expr._ops.push_back(Expr::Complement);
        }
    }

    template <class T>
    static void _Append(std::vector<T> &dst, std::vector<T> const &src) {
        dst.insert(dst.end(), src.begin(), src.end());
    }

    template <class T>
    static void _Append(std::vector<T> &dst, std::vector<T> &&src) {
        dst.insert(dst.end(), make_move_iterator(src.begin()),
                   make_move_iterator(src.end()));
    }

    Expr _expr;
    std::vector<_Operand> _stack;
};

static bool
ParsePathExpression(std::string const &inputStr,
                    std::string const &parseContext,
                    SdfPathExpression *pattern,
                    std::string *errMsg);

SdfPathExpression::SdfPathExpression(std::string const &inputStr,
                                     std::string const &parseContext)
{
    std::string errMsg;
    if (!inputStr.empty() &&
        !ParsePathExpression(inputStr, parseContext, this, &errMsg)) {
        *this = {};
        _parseError = errMsg;
        TF_RUNTIME_ERROR(errMsg);
    }
}

SdfPathExpression const &
SdfPathExpression::Everything()
{
    static SdfPathExpression const *theEverything =
        new SdfPathExpression(MakeAtom(SdfPathPattern::Everything()));
    return *theEverything;
}

SdfPathExpression const &
SdfPathExpression::EveryDescendant()
{
    static SdfPathExpression const *
        theEveryDescendant = new SdfPathExpression(".//");
    return *theEveryDescendant;
}

SdfPathExpression const &
SdfPathExpression::Nothing()
{
    static SdfPathExpression const *theNothing = new SdfPathExpression {};
    return *theNothing;
}

SdfPathExpression const &
SdfPathExpression::WeakerRef()
{
    static SdfPathExpression const *theWeaker = new SdfPathExpression {
        SdfPathExpression::MakeAtom(ExpressionReference::Weaker())
    };
    return *theWeaker;
}

SdfPathExpression
SdfPathExpression::MakeComplement(SdfPathExpression &&right)
{
    Sdf_PathExpressionBuilder builder;
    builder.Push(std::move(right));
    builder.Complement();
    return builder.Finish();
}

SdfPathExpression
SdfPathExpression::MakeOp(
    Op op, SdfPathExpression left, SdfPathExpression right)
{
    Sdf_PathExpressionBuilder builder;
    builder.Push(std::move(left));
    builder.Push(std::move(right));
    builder.Apply(op);
    return builder.Finish();
}

SdfPathExpression
SdfPathExpression::MakeAtom(ExpressionReference &&ref)
{
    /// Just push back a 'ExpressionRef' op and the ref itself.
    SdfPathExpression ret;
    ret._ops.push_back(ExpressionRef);
    ret._refs.push_back(std::move(ref));
    return ret;
}

SdfPathExpression
SdfPathExpression::MakeAtom(PathPattern &&pattern)
{
    /// Just push back a 'Pattern' op and the pattern itself.
    SdfPathExpression ret;
    ret._ops.push_back(Pattern);
    ret._patterns.push_back(std::move(pattern));
    return ret;
}

void
SdfPathExpression::WalkWithOpStack(
    TfFunctionRef<void (std::vector<std::pair<Op, int>> const &)> logic,
    TfFunctionRef<void (ExpressionReference const &)> ref,
    TfFunctionRef<void (PathPattern const &)> pattern) const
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
        case ExpressionRef:
        case Pattern:
            begins[i] = i;
            break;
        case Complement:
            begins[i] = begins[i-1];
            break;
        default:
            begins[i] = begins[begins[i-1]-1];
            break;
        }
    }

    // Calls are stored in forward order.
    using RefIter = std::vector<ExpressionReference>::const_iterator;
    RefIter curRef = _refs.begin();

    // Patterns are stored in forward order.
    using PatternIter = std::vector<PathPattern>::const_iterator;
    PatternIter curPattern = _patterns.begin();

    // A stack of operations and indexes tracks where we are in the
    // expression.  The indexes delimit the operands while processing an
    // operation:
    //
    // index ----->      0     1      2
    // operation -> Union(<lhs>, <rhs>)
    //
    // A parallel stack holds each operation's position in _ops.
    std::vector<std::pair<Op, int>> stack {1, {_ops.back(), 0}};
    std::vector<size_t> positions {1, _ops.size() - 1};

    while (!stack.empty()) {
        Op stackOp = stack.back().first;
        int &operandIndex = stack.back().second;
        int operandIndexEnd = 0;

        // Invoke 'ref' for ExpressionRef operations, 'pattern' for PathPattern
        // operation, otherwise 'logic'.
        if (stackOp == ExpressionRef) {
            ref(*curRef++);
        } else if (stackOp == Pattern) {
            pattern(*curPattern++);
        } else {
            logic(stack);
            operandIndex++;
            operandIndexEnd =
                (stackOp == Complement) ? 2 : 3; // Complement is a unary op.
        }

        // If we've reached the end of an operation, pop it from the stack,
        // otherwise push the next operand on.
        if (operandIndex == operandIndexEnd) {
            stack.pop_back();
            positions.pop_back();
        }
        else {
            // operandIndex was incremented above, so 1 means the left operand
            // is next and 2 means the right.  The right operand ends just
            // before this operation, and the left ends just before the right
            // begins.
            const size_t pos = positions.back();
            const size_t operandPos =
                (stackOp != Complement && operandIndex == 1)
                ? begins[pos-1] - 1 : pos - 1;
            stack.emplace_back(_ops[operandPos], 0);
            positions.push_back(operandPos);
        }
    }
}

void
SdfPathExpression::Walk(
    TfFunctionRef<void (Op, int)> logic,
    TfFunctionRef<void (ExpressionReference const &)> ref,
    TfFunctionRef<void (PathPattern const &)> pattern) const
{
    auto adaptLogic = [&logic](std::vector<std::pair<Op, int>> const &stack) {
        return logic(stack.back().first, stack.back().second);
    };
    return WalkWithOpStack(adaptLogic, ref, pattern);
}

SdfPathExpression
SdfPathExpression::TransformAtoms(
    TfFunctionRef<SdfPathExpression (ExpressionReference const &)> ref,
    TfFunctionRef<SdfPathExpression (PathPattern const &)> pattern) const
{
    Sdf_PathExpressionBuilder builder;

    auto logic = [&builder](Op op, int argIndex) {
        builder.WalkLogic(op, argIndex);
    };
    auto transformRef = [&builder, &ref](ExpressionReference const &r) {
        builder.Push(ref(r));
    };
    auto transformPattern = [&builder, &pattern](PathPattern const &p) {
        builder.Push(pattern(p));
    };
    Walk(logic, transformRef, transformPattern);

    return builder.Finish();
}

SdfPathExpression
SdfPathExpression::ReplacePrefix(SdfPath const &oldPrefix,
                                 SdfPath const &newPrefix) &&
{    
    if (IsEmpty()) {
        return {};
    }

    auto replaceRefPrefix = [&oldPrefix, &newPrefix](
        ExpressionReference const &ref) {
        // If the expression reference path doesn't have oldPrefix, keep it 
        // unchanged.
        if (!ref.path.HasPrefix(oldPrefix)) {
            return MakeAtom(ref);
        }
        ExpressionReference newRef (ref);
        newRef.path = newRef.path.ReplacePrefix(oldPrefix, newPrefix);

        // If replacing the prefix returns an empty path, we set the current
        // expression reference to empty. Otherwise, we save the updated path.
        if (newRef.path.IsEmpty() && !ref.path.IsEmpty()) {
            return Nothing();
        }
        return MakeAtom(std::move(newRef));
    };
    
    auto replacePatternPrefix = [&oldPrefix, &newPrefix](
        PathPattern const &pattern) {
        // If the pattern doesn't have oldPrefix, keep it unchanged.
        if (!pattern.GetPrefix().HasPrefix(oldPrefix)) {
            return MakeAtom(pattern);
        }

        SdfPath newPatternPrefix = 
            pattern.GetPrefix().ReplacePrefix(oldPrefix, newPrefix);

        // If replacing the prefix returns an empty path, we set the current
        // pattern to empty. Otherwise, we save the updated pattern.
        if (newPatternPrefix.IsEmpty() && !pattern.GetPrefix().IsEmpty()) {
            return Nothing();
        }
        PathPattern newPattern(pattern);
        newPattern.SetPrefix(newPatternPrefix);
        return MakeAtom(std::move(newPattern));
    };

    return TransformAtoms(replaceRefPrefix, replacePatternPrefix);
}

bool
SdfPathExpression::IsAbsolute() const
{
    for (auto &ref: _refs) {
        if (!ref.path.IsEmpty() && !ref.path.IsAbsolutePath()) {
            return false;
        }
    }
    for (auto const &pat: _patterns) {
        if (!pat.GetPrefix().IsAbsolutePath()) {
            return false;
        }
    }
    return true;
}

SdfPathExpression
SdfPathExpression::MakeAbsolute(SdfPath const &anchor) &&
{
    // We are an rvalue so we mutate & return ourselves.
    for (auto &ref: _refs) {
        ref.path = ref.path.MakeAbsolutePath(anchor);
    }
    for (auto &pattern: _patterns) {
        pattern.SetPrefix(pattern.GetPrefix().MakeAbsolutePath(anchor));
    }
    return std::move(*this);
}

bool
SdfPathExpression::ContainsWeakerExpressionReference() const
{
    for (ExpressionReference const &ref: _refs) {
        if (ref.name == "_") {
            return true;
        }
    }
    return false;
}

SdfPathExpression
SdfPathExpression::ResolveReferences(
    TfFunctionRef<
    SdfPathExpression (ExpressionReference const &)> resolve) &&
{
    if (IsEmpty()) {
        return {};
    }
    auto patternIdent = [](PathPattern const &pattern) {
        return MakeAtom(pattern);
    };
    return TransformAtoms(resolve, patternIdent);
}

SdfPathExpression
SdfPathExpression::ComposeOver(SdfPathExpression const &weaker) &&
{
    if (IsEmpty()) {
        return std::move(*this);
    }
    auto resolve = [&weaker](ExpressionReference const &ref) {
        return ref.name == "_" ? weaker : SdfPathExpression::MakeAtom(ref);
    };
    return std::move(*this).ResolveReferences(resolve);
}

std::string
SdfPathExpression::GetText() const
{
    std::string result;
    if (IsEmpty()) {
        return result;
    }

    auto opName = [](Op k) {
        switch (k) {
        case Complement: return "~";
        case ImpliedUnion: return " ";
        case Union: return " + ";
        case Intersection: return " & ";
        case Difference: return " - ";
        default: break;
        };
        return "<unknown>";
    };

    auto printLogic = [&opName, &result](
        std::vector<std::pair<Op, int>> const &stack) {

        const Op op = stack.back().first;
        const int argIndex = stack.back().second;
        
        // Parenthesize this subexpression if we have a parent op, and either:
        // - the parent op has a stronger precedence than this op
        // - the parent op has the same precedence as this op, and this op is
        //   the right-hand-side of the parent op.
        bool parenthesize = false;
        if (stack.size() >= 2 /* has a parent op */) {
            Op parentOp;
            int parentIndex;
            std::tie(parentOp, parentIndex) = stack[stack.size()-2];
            parenthesize =
                parentOp < op || (parentOp == op && parentIndex == 2);
        }

        if (parenthesize && argIndex == 0) {
            result += '(';
        }
        if (op == Complement ? argIndex == 0 : argIndex == 1) {
            result += opName(op);
        }
        if (parenthesize &&
            (op == Complement ? argIndex == 1 : argIndex == 2)) {
            result += ')';
        }                
    };

    auto printExprRef = [&result](ExpressionReference const &ref) {
        result += "%" + ref.path.GetAsString();
        result += (ref.name == "_") ? "_" : ":" + ref.name;
    };

    auto printPathPattern = [&result](PathPattern const &pattern) {
        result += pattern.GetText();
    };

    WalkWithOpStack(printLogic, printExprRef, printPathPattern);
    
    return result;
}

std::ostream &
operator<<(std::ostream &out, SdfPathExpression const &expr)
{
    return out << expr.GetText();
}    

////////////////////////////////////////////////////////////////////////
// Parsing code.
struct Sdf_PathExprBuilder
{
    Sdf_PathExprBuilder() { OpenGroup(); }
    
    void PushOp(SdfPathExpression::Op op) {
        // Reduce while prior ops in this group have higher precedence.
        std::vector<SdfPathExpression::Op> &opStack = _opStacks.back();
        while (!opStack.empty() && opStack.back() <= op) {
            _Reduce();
        }
        opStack.push_back(op);
    }

    void PushExpressionRef(SdfPath &&path, std::string &&name) {
        _builder.PushAtom({ std::move(path), std::move(name) });
    }

    void PushPattern(SdfPathPattern &&pattern) {
        _builder.PushAtom(std::move(pattern));
    }

    // A group's operands are the builder's top operands, so a group only needs
    // its own operator stack.
    void OpenGroup() { _opStacks.emplace_back(); }

    void CloseGroup() {
        _ReduceGroup();
        _opStacks.pop_back();
    }

    // The number of open groups, maintained by the grammar's group rules;
    // see SdfPredicateExpressionParser::AddGroupDepth.
    size_t groupDepth = 0;

    SdfPathExpression Finish() {
        _ReduceGroup();
        _opStacks.clear();
        return _builder.Finish();
    }

private:
    void _Reduce() {
        SdfPathExpression::Op op = _opStacks.back().back();
        _opStacks.back().pop_back();
        if (op == SdfPathExpression::Complement) {
            // Complement is the only unary op.
            _builder.Complement();
        }
        else {
            // All other ops are all binary.
            _builder.Apply(op);
        }
    }

    void _ReduceGroup() {
        while (!_opStacks.back().empty()) {
            _Reduce();
        }
    }

    Sdf_PathExpressionBuilder _builder;
    std::vector<std::vector<SdfPathExpression::Op>> _opStacks;
};

////////////////////////////////////////////////////////////////////////
// Path expression grammar

namespace {

using namespace PXR_PEGTL_NAMESPACE;

template <class Rule> using OptSpaced = pad<Rule, blank>;

////////////////////////////////////////////////////////////////////////
// Expression references.
struct DotDot  : two<'.'> {};
struct DotDots : list<DotDot, one<'/'>> {};

// Named so the Errors class can target it for both ':' and '/' contexts.
struct ExpressionRefIdent : identifier {};

// ':' commits to requiring an identifier (the reference name).
struct ExpressionRefName : if_must<one<':'>, ExpressionRefIdent> {};

// '/' commits to requiring an identifier (a path component).
struct ExpressionRefPathSep : if_must<one<'/'>, ExpressionRefIdent> {};

struct ExpressionRefPathAndName :
    seq<ExpressionRefIdent, star<ExpressionRefPathSep>, ExpressionRefName> {};

// '/' at absolute start commits to requiring a path-and-name.
struct AbsExpressionRefPath : if_must<one<'/'>, ExpressionRefPathAndName> {};

// '/' after optional DotDots commits to a path-and-name;
// no '/' means just a bare ':name' reference.
struct RelExpressionRefPath :
    seq<opt<DotDots>,
        if_must_else<one<'/'>,
                     ExpressionRefPathAndName, ExpressionRefName>> {};

struct ExpressionRefPath :
    sor<AbsExpressionRefPath, RelExpressionRefPath> {};

struct WeakerRef :
    seq<string<'%', '_'>, not_at<sor<identifier_other, one<':'>>>> {};

struct ExpressionReference :
    sor<WeakerRef, seq<one<'%'>, ExpressionRefPath>> {};


////////////////////////////////////////////////////////////////////////
// Path exprs.

struct PathSetComplement    : one<'~'> {};
struct PathSetImpliedUnion  : plus<blank> {};
struct PathSetUnion         : one<'+'> {};
struct PathSetIntersection  : one<'&'> {};
struct PathSetDifference    : one<'-'> {};

struct PathExprAtom
    : sor<ExpressionReference, SdfPathPatternParser::PathPattern> {};

struct PathExprComplement : OptSpaced<PathSetComplement> {};

// Groups are flat tokens around atoms; see AddGroupDepth in
// predicateExpressionParser.h.
struct PathExprOpenGroup
    : SdfPredicateExpressionParser::GroupOpen<Sdf_PathExprBuilder> {};
struct PathExprCloseGroup
    : SdfPredicateExpressionParser::GroupClose<Sdf_PathExprBuilder> {};

// An optionally complemented '('.  The lookahead keeps a '~' that precedes an
// atom from being consumed here, since its action would run twice.
struct PathExprGroupStart : seq<
    at<opt<PathExprComplement>, one<'('>>,
    opt<PathExprComplement>,
    PathExprOpenGroup> {};

// Named so a group's first atom gets a targeted error message.  Further
// complemented groups may precede it.
struct GroupedPathExpr : seq<
    star<PathExprGroupStart>, opt<PathExprComplement>, PathExprAtom> {};

struct PathFactor : seq<
    opt<PathExprComplement>,
    if_then_else<PathExprOpenGroup, must<GroupedPathExpr>, PathExprAtom>,
    star<PathExprCloseGroup>> {};

// Explicit binary operators: once consumed, a PathFactor is required.
// opt<> around the whole expression keeps implicit union as a fallback.
struct ExplicitPathOperator : sor<
    OptSpaced<PathSetUnion>,
    OptSpaced<PathSetIntersection>,
    OptSpaced<PathSetDifference>> {};

struct PathExprStep : if_must<ExplicitPathOperator, PathFactor> {};

// Implied union (whitespace-separated): lookahead required because trailing
// whitespace must not commit to a following factor.  A factor that begins
// with '(' or an atom either matches or raises an error, so the lookahead
// checks only that, which keeps it from spanning group tokens.
struct ImpliedUnionStep : seq<
    at<PathSetImpliedUnion, opt<PathExprComplement>,
       sor<one<'('>, PathExprAtom>>,
    PathSetImpliedUnion,
    PathFactor> {};

// Named for the error message when a group is not closed.
struct PathExprMissingCloseGroup : one<')'> {};

struct PathExpr : seq<
    PathFactor,
    star<sor<PathExprStep, ImpliedUnionStep>>,
    SdfPredicateExpressionParser::GroupsClosed<
        Sdf_PathExprBuilder, PathExprMissingCloseGroup>> {};

// Named wrapper so the Errors class can provide a top-level message when
// the entire expression fails to match.
struct TopLevelPathExpr : OptSpaced<PathExpr> {};

// Wrap eolf so we can attach a targeted error message without specializing
// the PEGTL built-in directly.
struct PathExprEnd : eolf {};

////////////////////////////////////////////////////////////////////////
// Errors
//
// Inherits from SdfPathPatternParser::Errors, which in turn inherits from
// SdfPredicateExpressionParser::Errors. Each layer handles only its own
// grammar's rules; errors from embedded grammars propagate automatically.

template <class Rule>
struct Errors : SdfPathPatternParser::Errors<Rule> {};

#define PARSE_ERROR(rule, msg)                                              \
    template <> struct Errors<rule>                                         \
        : SdfPathPatternParser::Errors<rule> {                              \
        template <class Input, class... States>                             \
        [[noreturn]] static void raise(Input const &in, States &&...) {     \
            throw parse_error(msg, in);                                     \
        }                                                                   \
    }

PARSE_ERROR(TopLevelPathExpr,        "expected path expression");
PARSE_ERROR(PathExprEnd,             "expected end of path expression");
PARSE_ERROR(PathFactor,              "expected path expression after operator");
PARSE_ERROR(GroupedPathExpr,         "expected path expression after '('");
PARSE_ERROR(PathExprMissingCloseGroup,
            "expected ')' to close expression group");
PARSE_ERROR(ExpressionRefIdent,      "expected identifier");
PARSE_ERROR(ExpressionRefPathAndName,"expected expression reference path "
                                     "after '/'");

#undef PARSE_ERROR

////////////////////////////////////////////////////////////////////////
// Actions /////////////////////////////////////////////////////////////

template <class Rule>
struct PathExprAction : nothing<Rule> {};

template <>
struct PathExprAction<WeakerRef>
{
    template <class Input>
    static void apply(Input const &in, Sdf_PathExprBuilder &builder) {
        builder.PushExpressionRef(SdfPath(), "_");
    }
};

template <>
struct PathExprAction<ExpressionRefPath>
{
    template <class Input>
    static void apply(Input const &in, Sdf_PathExprBuilder &builder) {
        std::string pathPart = TfStringGetBeforeSuffix(in.string(), ':');
        builder.PushExpressionRef(
            pathPart.empty() ? SdfPath() : SdfPath(pathPart),
            TfStringGetSuffix(in.string(), ':'));
    }
};

template <SdfPathExpression::Op op>
struct PathExprOpAction
{
    template <class Input>
    static void apply(Input const &in, Sdf_PathExprBuilder &builder) {
        builder.PushOp(op);
    }
};

template <> struct PathExprAction<PathSetComplement>
    : PathExprOpAction<SdfPathExpression::Complement> {};
template <> struct PathExprAction<PathSetImpliedUnion>
    : PathExprOpAction<SdfPathExpression::ImpliedUnion> {};
template <> struct PathExprAction<PathSetUnion>
    : PathExprOpAction<SdfPathExpression::Union> {};
template <> struct PathExprAction<PathSetIntersection>
    : PathExprOpAction<SdfPathExpression::Intersection> {};
template <> struct PathExprAction<PathSetDifference>
    : PathExprOpAction<SdfPathExpression::Difference> {};

template <>
struct PathExprAction<PathExprOpenGroup>
{
    template <class Input>
    static void apply(Input const &in, Sdf_PathExprBuilder &builder) {
        builder.OpenGroup();
    }
};

template <>
struct PathExprAction<PathExprCloseGroup>
{
    template <class Input>
    static void apply(Input const &in, Sdf_PathExprBuilder &builder) {
        builder.CloseGroup();
    }
};

// This rule dispatches to the PathPatternAction to build the pattern, then we
// can consume it in the 'success' member function.
template <>
struct PathExprAction<SdfPathPatternParser::PathPattern>
    : change_action_and_states<
    SdfPathPatternActions::PathPatternAction,
    SdfPathPatternActions::PatternBuilder>
{
    template <class Input>
    static void success(Input const &,
                        SdfPathPatternActions::PatternBuilder &patternBuilder,
                        Sdf_PathExprBuilder &builder) {
        builder.PushPattern(std::move(patternBuilder.pattern));
    }
};

} // anon

////////////////////////////////////////////////////////////////////////
// Parsing driver.

static bool
ParsePathExpression(std::string const &inputStr,
                    std::string const &parseContext,
                    SdfPathExpression *expr,
                    std::string *errMsgOut)
{
    Sdf_PathExprBuilder builder;
    try {
        parse<must<TopLevelPathExpr, PathExprEnd>, PathExprAction, Errors>(
            string_input<> { inputStr,
                parseContext.empty() ? "<input>" : parseContext.c_str()
            }, builder);
        if (expr) {
            *expr = builder.Finish();
        }
    }
    catch (parse_error const &err) {
        if (errMsgOut) {
            std::string location;
            auto const &positions = err.positions();
            if (!positions.empty()) {
                // column is 1-based
                const size_t col = positions.front().column;
                const size_t idx = col - 1;
                if (col >= 1 && idx < inputStr.size()) {
                    location = TfStringPrintf(
                        " at character %zu ('%c')", col, inputStr[idx]);
                }
                else {
                    location = TfStringPrintf(" at character %zu", col);
                }
            }
            *errMsgOut = TfStringPrintf(
                "Ill-formed path expression <%s>%s: %s",
                inputStr.c_str(),
                location.c_str(),
                std::string(err.message()).c_str());
        }
        return false;
    }
    return true;
}

PXR_NAMESPACE_CLOSE_SCOPE
