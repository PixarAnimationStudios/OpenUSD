//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/pxr.h"
#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/ostreamMethods.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/usd/sdf/path.h"
#include "pxr/usd/sdf/pathExpression.h"
#include "pxr/usd/sdf/pathExpressionEval.h"
#include "pxr/usd/sdf/pathPattern.h"
#include "pxr/usd/sdf/predicateLibrary.h"
#include "pxr/base/vt/valueComposeOver.h"

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

struct PathIdentity {
    SdfPath operator()(SdfPath const &p) const { return p; }
};

static SdfPredicateLibrary<SdfPath const &> const &
GetBasicPredicateLib() {
    // Super simple predicate library for paths for testing.
    static auto theLib = SdfPredicateLibrary<SdfPath const &>()
        .Define("isPrimPath", [](SdfPath const &p) {
            return p.IsPrimPath();
        })
        .Define("isPropertyPath", [](SdfPath const &p) {
            return p.IsPropertyPath();
        })
        .Define("capital", [](SdfPath const &p) {
            std::string const &name = p.GetName();
            auto isCap = [](char l) { return 'A' <= l && l <= 'Z'; };
            return !name.empty() && isCap(name[0]);
        })
        ;
    return theLib;
}

struct MatchEval {
    explicit MatchEval(SdfPathExpression const &expr)
        : _eval(SdfMakePathExpressionEval(expr, GetBasicPredicateLib())) {}
    explicit MatchEval(std::string const &exprStr) :
        MatchEval(SdfPathExpression(exprStr)) {}
    SdfPredicateFunctionResult
    Match(SdfPath const &p) {
        return _eval.Match(p, PathIdentity {});
    }
    SdfPathExpressionEval<SdfPath const &> _eval;
};

} // anon

static void
TestBasics()
{
    {
        auto eval = MatchEval { SdfPathExpression("/foo//") };
        TF_AXIOM(eval.Match(SdfPath("/foo")));
        TF_AXIOM(eval.Match(SdfPath("/foo/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/bar/baz")));
        TF_AXIOM(!eval.Match(SdfPath("/bar")));
    }

    {
        auto eval = MatchEval { 
            SdfPathExpression("/foo//{isPrimPath}") };
        TF_AXIOM(eval.Match(SdfPath("/foo")));
    }    

    {
        // Allow leading & trailing whitespace.
        TF_AXIOM(SdfPathExpression("  /foo//bar").GetText() == "/foo//bar");
        TF_AXIOM(SdfPathExpression("  /foo//bar ").GetText() == "/foo//bar");
        TF_AXIOM(SdfPathExpression("/foo//bar ").GetText() == "/foo//bar");
        TF_AXIOM(SdfPathExpression("  /foo /bar").GetText() == "/foo /bar");
        TF_AXIOM(SdfPathExpression("  /foo /bar ").GetText() == "/foo /bar");
        TF_AXIOM(SdfPathExpression("/foo /bar ").GetText() == "/foo /bar");
    }
    
    {
        auto eval = MatchEval { SdfPathExpression("/foo//bar") };
        
        TF_AXIOM(eval.Match(SdfPath("/foo/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/y/z/bar")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar/baz")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar.baz")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar.baz:buz")));
        TF_AXIOM(!eval.Match(SdfPath("/foo.bar")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z.bar")));
    }
    
    {
        auto eval = MatchEval { SdfPathExpression("/foo/bar/*") };
        
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar"))); 
        TF_AXIOM(eval.Match(SdfPath("/foo/bar/x")));
        TF_AXIOM(eval.Match(SdfPath("/foo/bar/y")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar/x/y")));
    }

    {
        auto eval = MatchEval { SdfPathExpression("//foo/bar/baz/qux/quux") };
        
        TF_AXIOM(!eval.Match(SdfPath("/foo")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar/baz")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar/baz/qux")));

        TF_AXIOM(eval.Match(SdfPath("/foo/bar/baz/qux/quux")));
        TF_AXIOM(eval.Match(SdfPath("/foo/foo/bar/baz/qux/quux")));
        TF_AXIOM(eval.Match(SdfPath("/foo/bar/foo/bar/baz/qux/quux")));
        TF_AXIOM(eval.Match(SdfPath("/foo/bar/baz/foo/bar/baz/qux/quux")));
        TF_AXIOM(eval.Match(SdfPath("/foo/bar/baz/qux/foo/bar/baz/qux/quux")));
    }

    {
        auto eval = MatchEval { SdfPathExpression("/foo*//bar") };
        
        TF_AXIOM(eval.Match(SdfPath("/foo/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/y/z/bar")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar/baz")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar.baz")));

        TF_AXIOM(eval.Match(SdfPath("/foo1/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo12/x/bar")));
        TF_AXIOM(eval.Match(SdfPath("/fooBar/x/y/z/bar")));
        TF_AXIOM(!eval.Match(SdfPath("/fooX/x/y/z/bar/baz")));
        TF_AXIOM(!eval.Match(SdfPath("/fooY/x/y/z/bar.baz")));
        TF_AXIOM(!eval.Match(SdfPath("/fooY/x/y/z/bar.baz:buz")));
    }

    {
        auto eval = MatchEval { SdfPathExpression("/foo*//bar{isPrimPath}") };
        
        TF_AXIOM(eval.Match(SdfPath("/foo/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/y/z/bar")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar/baz")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar.baz")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar.baz:buz")));

        TF_AXIOM(eval.Match(SdfPath("/foo1/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo12/x/bar")));
        TF_AXIOM(eval.Match(SdfPath("/fooBar/x/y/z/bar")));
        TF_AXIOM(!eval.Match(SdfPath("/fooX/x/y/z/bar/baz")));
        TF_AXIOM(!eval.Match(SdfPath("/fooY/x/y/z/bar.baz")));
        TF_AXIOM(!eval.Match(SdfPath("/fooY/x/y/z/bar.baz:buz")));
    }

    {
        auto eval = MatchEval { 
            SdfPathExpression("/foo*//bar//{isPrimPath}") };
        
        TF_AXIOM(eval.Match(SdfPath("/foo/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/bar/a")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/bar/b")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/y/z/bar/c")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/y/z/bar/baz")));
        TF_AXIOM(eval.Match(SdfPath("/foo/x/y/z/bar/baz/qux")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar/baz.attr")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar/baz/qux.attr")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/x/y/z/bar/baz/qux.ns:attr")));

        TF_AXIOM(eval.Match(SdfPath("/fooXYZ/bar")));
        TF_AXIOM(eval.Match(SdfPath("/fooXYZ/bar/a")));
        TF_AXIOM(eval.Match(SdfPath("/fooABC/x/bar")));
        TF_AXIOM(eval.Match(SdfPath("/fooABC/x/bar/a/b/c")));
        TF_AXIOM(eval.Match(SdfPath("/foo123/x/y/z/bar/x")));
        TF_AXIOM(eval.Match(SdfPath("/fooASDF/x/y/z/bar/baz")));
        TF_AXIOM(eval.Match(SdfPath("/foo___/x/y/z/bar/baz/qux")));
        TF_AXIOM(!eval.Match(SdfPath("/foo_bar/x/y/z/bar/baz.attr")));
        TF_AXIOM(!eval.Match(SdfPath("/foo_baz/x/y/z/bar/baz/qux.attr")));
        TF_AXIOM(!eval.Match(SdfPath("/foo_baz/x/y/z/bar/baz/qux.ns:attr")));
    }
    
    {
        auto eval = MatchEval { 
            SdfPathExpression("/a /b /c /d/e/f") };

        TF_AXIOM(eval.Match(SdfPath("/a")));
        TF_AXIOM(eval.Match(SdfPath("/b")));
        TF_AXIOM(eval.Match(SdfPath("/c")));
        TF_AXIOM(eval.Match(SdfPath("/d/e/f")));

        TF_AXIOM(!eval.Match(SdfPath("/a/b")));
        TF_AXIOM(!eval.Match(SdfPath("/b/c")));
        TF_AXIOM(!eval.Match(SdfPath("/c/d")));
        TF_AXIOM(!eval.Match(SdfPath("/d/e")));
    }

    {
        auto eval = MatchEval { 
            SdfPathExpression("/a// - /a/b/c") };

        TF_AXIOM(eval.Match(SdfPath("/a")));
        TF_AXIOM(eval.Match(SdfPath("/a/b")));
        TF_AXIOM(!eval.Match(SdfPath("/a/b/c")));
        TF_AXIOM(eval.Match(SdfPath("/a/b/c/d")));
        TF_AXIOM(eval.Match(SdfPath("/a/b/x")));
        TF_AXIOM(eval.Match(SdfPath("/a/b/y")));
    }

    {
        auto eval = MatchEval { 
            SdfPathExpression("/a//{isPropertyPath} - /a/b.c") };

        TF_AXIOM(!eval.Match(SdfPath("/a")));
        TF_AXIOM(eval.Match(SdfPath("/a.b")));
        TF_AXIOM(!eval.Match(SdfPath("/a/b")));
        TF_AXIOM(!eval.Match(SdfPath("/a/b.c")));
        TF_AXIOM(eval.Match(SdfPath("/a/b.ns:c")));
        TF_AXIOM(eval.Match(SdfPath("/a/b.yes")));
        TF_AXIOM(eval.Match(SdfPath("/a/b.ns:yes")));
        TF_AXIOM(!eval.Match(SdfPath("/a/b/c")));
        TF_AXIOM(eval.Match(SdfPath("/a/b/c.d")));
        TF_AXIOM(eval.Match(SdfPath("/a/b/c.ns:d")));
        TF_AXIOM(!eval.Match(SdfPath("/a/b/x")));
        TF_AXIOM(eval.Match(SdfPath("/a/b/x.y")));
        TF_AXIOM(eval.Match(SdfPath("/a/b/x.ns:y")));
    }

    {
        auto eval = MatchEval { SdfPathExpression("/[abc]") };
        TF_AXIOM(eval.Match(SdfPath("/a")));
        TF_AXIOM(eval.Match(SdfPath("/b")));
        TF_AXIOM(eval.Match(SdfPath("/c")));
        TF_AXIOM(!eval.Match(SdfPath("/d")));
        TF_AXIOM(!eval.Match(SdfPath("/abc")));
    }

    {
        // Bracket class at start, wildcard after
        auto eval = MatchEval { SdfPathExpression("/[abc]*") };
        TF_AXIOM(eval.Match(SdfPath("/a")));
        TF_AXIOM(eval.Match(SdfPath("/aXYZ")));
        TF_AXIOM(eval.Match(SdfPath("/bFoo")));
        TF_AXIOM(!eval.Match(SdfPath("/dFoo")));
    }

    {
        // Range in bracket class
        auto eval = MatchEval { SdfPathExpression("/[a-z]*") };
        TF_AXIOM(eval.Match(SdfPath("/foo")));
        TF_AXIOM(eval.Match(SdfPath("/bar")));
        TF_AXIOM(!eval.Match(SdfPath("/Foo")));
        TF_AXIOM(!eval.Match(SdfPath("/123")));
    }    
    
    {
        auto eval = MatchEval { SdfPathExpression("/foo/bar.*") };
        TF_AXIOM(eval.Match(SdfPath("/foo/bar.x")));
        TF_AXIOM(eval.Match(SdfPath("/foo/bar.myProp")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar/x")));
    }

    {
        // Namespaced property wildcard
        auto eval = MatchEval { SdfPathExpression("/foo/bar.ns:*") };
        TF_AXIOM(eval.Match(SdfPath("/foo/bar.ns:x")));
        TF_AXIOM(eval.Match(SdfPath("/foo/bar.ns:myProp")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar.otherNs:x")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar.x")));
    }

    {
        // Bare predicate on an element (no wildcard text)
        auto eval = MatchEval { SdfPathExpression("/foo/{isPrimPath}") };
        TF_AXIOM(eval.Match(SdfPath("/foo/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/anything")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar.prop")));
    }

    {
        // Wildcard + predicate combined
        auto eval = MatchEval { SdfPathExpression("/foo/bar*{isPrimPath}") };
        TF_AXIOM(eval.Match(SdfPath("/foo/bar")));
        TF_AXIOM(eval.Match(SdfPath("/foo/barXYZ")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar.prop")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/baz")));
    }

    {
        // ComposeOver
        SdfPathExpression a("/a");
        SdfPathExpression b("%_ /b");
        SdfPathExpression c("%_ /c");

        TF_AXIOM(!a.ContainsExpressionReferences());
        TF_AXIOM(!a.ContainsWeakerExpressionReference());
        TF_AXIOM(b.ContainsExpressionReferences());
        TF_AXIOM(b.ContainsWeakerExpressionReference());
        TF_AXIOM(c.ContainsExpressionReferences());
        TF_AXIOM(c.ContainsWeakerExpressionReference());
        
        SdfPathExpression composed = c.ComposeOver(b).ComposeOver(a);

        TF_AXIOM(!composed.ContainsExpressionReferences());
        TF_AXIOM(!composed.ContainsWeakerExpressionReference());
        TF_AXIOM(composed.IsComplete());
        TF_AXIOM(composed == SdfPathExpression { "/a /b /c" });
        
        auto eval = MatchEval { composed };

        TF_AXIOM(eval.Match(SdfPath("/a")));
        TF_AXIOM(eval.Match(SdfPath("/b")));
        TF_AXIOM(eval.Match(SdfPath("/c")));
        TF_AXIOM(!eval.Match(SdfPath("/d")));

        // Nothing over something should be Nothing.
        const auto nothing = SdfPathExpression::Nothing();
        TF_AXIOM(nothing.ComposeOver(a) == nothing);
        TF_AXIOM(nothing.ComposeOver(b) == nothing);
        TF_AXIOM(nothing.ComposeOver(c) == nothing);

        // Test VtValueComposeOver with PathExpressions.
        {
            TF_AXIOM(VtValueCanComposeOver(b, a));
            TF_AXIOM(VtValueCanComposeOver(c, b));
            
            VtValue composedVal =
                VtValueComposeOver(c, VtValueComposeOver(b, a));

            TF_AXIOM(composedVal.IsHolding<SdfPathExpression>());

            SdfPathExpression composed = composedVal.Get<SdfPathExpression>();

            TF_AXIOM(!composed.ContainsExpressionReferences());
            TF_AXIOM(!composed.ContainsWeakerExpressionReference());
            TF_AXIOM(composed.IsComplete());
            TF_AXIOM(composed == SdfPathExpression { "/a /b /c" });

            // Composing over the VtBackground should resolve out `%_`.
            {
                VtValue composedBCVal = VtValueComposeOver(
                    VtValueComposeOver(c, b), VtBackground);
                
                TF_AXIOM(composedBCVal.IsHolding<SdfPathExpression>());

                SdfPathExpression composed =
                    composedBCVal.Get<SdfPathExpression>();
                
                TF_AXIOM(!composed.ContainsExpressionReferences());
                TF_AXIOM(!composed.ContainsWeakerExpressionReference());
                TF_AXIOM(composed.IsComplete());
                TF_AXIOM(composed == SdfPathExpression { "/b /c" });
            }
        }
    }

    {
        // ResolveReferences
        SdfPathExpression refs("/a %_ %:foo - %:bar");
        SdfPathExpression weaker("/weaker");
        SdfPathExpression foo("/foo//");
        SdfPathExpression bar("/foo/bar//");

        TF_AXIOM(refs.ContainsExpressionReferences());
        TF_AXIOM(!weaker.ContainsExpressionReferences());
        TF_AXIOM(!foo.ContainsExpressionReferences());
        TF_AXIOM(!bar.ContainsExpressionReferences());

        auto resolveRefs =
            [&](SdfPathExpression::ExpressionReference const &ref) {
                if (ref.name == "_") { return weaker; }
                else if (ref.name == "foo") { return foo; }
                else if (ref.name == "bar") { return bar; }
                return SdfPathExpression {};
            };

        SdfPathExpression resolved = refs.ResolveReferences(resolveRefs);

        TF_AXIOM(!resolved.ContainsExpressionReferences());
        TF_AXIOM(resolved.IsComplete());

        // Resolved should be "/a /weaker /foo// - /foo/bar//"
        auto eval = MatchEval { resolved };

        TF_AXIOM(eval.Match(SdfPath("/a")));
        TF_AXIOM(eval.Match(SdfPath("/weaker")));
        TF_AXIOM(eval.Match(SdfPath("/foo")));
        TF_AXIOM(eval.Match(SdfPath("/foo/child")));
        TF_AXIOM(!eval.Match(SdfPath("/a/b")));
        TF_AXIOM(!eval.Match(SdfPath("/weaker/c")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar")));
        TF_AXIOM(!eval.Match(SdfPath("/foo/bar/baz")));

        // ResolveReferences() with the empty expression should produce the
        // empty expression.
        TF_AXIOM(SdfPathExpression().ResolveReferences(resolveRefs).IsEmpty());
    }

    {
        // TransformAtoms
        using ExprRef = SdfPathExpression::ExpressionReference;
        using PathPattern = SdfPathExpression::PathPattern;

        SdfPathExpression e("/a %:r - /b// & /c");
        auto ident = [](auto const &atom) {
            return SdfPathExpression::MakeAtom(atom);
        };
        TF_AXIOM(e.TransformAtoms(ident, ident) == e);

        auto refFn = [](ExprRef const &) {
            return SdfPathExpression("/r1 /r2");
        };
        auto patFn = [](PathPattern const &pat) {
            if (pat.GetText() == "/a") {
                return SdfPathExpression("/x + /y");
            }
            if (pat.GetText() == "/b//") {
                return SdfPathExpression::Nothing();
            }
            return SdfPathExpression::MakeAtom(pat);
        };
        // (/a %:r) - (/b// & /c) -> ((/x + /y) (/r1 /r2)) - Nothing
        TF_AXIOM(e.TransformAtoms(refFn, patFn) ==
                 SdfPathExpression("(/x + /y) (/r1 /r2)"));

        auto everything = [](PathPattern const &) {
            return SdfPathExpression::Everything();
        };
        TF_AXIOM(SdfPathExpression("/a + /b").TransformAtoms(
                     ident, everything) == SdfPathExpression::Everything());
        TF_AXIOM(SdfPathExpression("/a - /b").TransformAtoms(
                     ident, everything).IsEmpty());
        TF_AXIOM(SdfPathExpression().TransformAtoms(ident, ident).IsEmpty());
    }

    {
        // Check MakeAbsolute.
        SdfPathExpression e("foo ../bar baz//qux");
        TF_AXIOM(!e.IsAbsolute());
        TF_AXIOM(!e.ContainsExpressionReferences());
        SdfPathExpression abs = e.MakeAbsolute(SdfPath("/World/test"));
        // abs should be: "/World/test/foo /World/bar /World/test/baz//qux"
        TF_AXIOM(abs.IsAbsolute());
        TF_AXIOM(abs.IsComplete());

        auto eval = MatchEval { abs };

        TF_AXIOM(eval.Match(SdfPath("/World/test/foo")));
        TF_AXIOM(!eval.Match(SdfPath("/World/test/bar")));
        TF_AXIOM(eval.Match(SdfPath("/World/bar")));
        TF_AXIOM(eval.Match(SdfPath("/World/test/baz/qux")));
        TF_AXIOM(eval.Match(SdfPath("/World/test/baz/a/b/c/qux")));

        // ReplacePrefix.
        {
            SdfPathExpression home =
                abs.ReplacePrefix(SdfPath("/World"), SdfPath("/Home"));
            
            auto eval = MatchEval { home };

            TF_AXIOM(eval.Match(SdfPath("/Home/test/foo")));
            TF_AXIOM(!eval.Match(SdfPath("/Home/test/bar")));
            TF_AXIOM(eval.Match(SdfPath("/Home/bar")));
            TF_AXIOM(eval.Match(SdfPath("/Home/test/baz/qux")));
            TF_AXIOM(eval.Match(SdfPath("/Home/test/baz/a/b/c/qux")));

            // Test ReplacePrefix when newPrefix is empty. This should remove all
            // expression refs and path patterns that had oldPrefix.
            SdfPathExpression noPrefix("/World/test/foo /World/bar "
                "/World/test/baz//qux %/World/test:otherRef /Other/foo* //World");

            SdfPathExpression after = noPrefix.ReplacePrefix(
                SdfPath("/World"), SdfPath());
            TF_AXIOM(after.GetText() == "/Other/foo* //World");

            auto evl = MatchEval { after };
            TF_AXIOM(!evl.Match(SdfPath("/World/test/foo")));
            TF_AXIOM(!evl.Match(SdfPath("/World/bar")));
            TF_AXIOM(!evl.Match(SdfPath("/World/test/baz/qux")));
            TF_AXIOM(evl.Match(SdfPath("/Other/foobar")));
            TF_AXIOM(evl.Match(SdfPath("/World")));

            // Ensure the path expression resolves to nothing if its only contents are
            // a prefix that is deleted.
            noPrefix = SdfPathExpression("/World/bar");
            after = noPrefix.ReplacePrefix(SdfPath("/World/bar"), SdfPath(""));
            TF_AXIOM(after == SdfPathExpression::Nothing());

            evl = MatchEval { after };
            TF_AXIOM(!evl.Match(SdfPath("/World/bar")));

            // Ensure the path expression can resolve to everything
            SdfPathExpression everything("~/foo/bar");
            evl = MatchEval { everything };
            TF_AXIOM(!evl.Match(SdfPath("/foo/bar")));
            TF_AXIOM(evl.Match(SdfPath("/baz")));
            after = everything.ReplacePrefix(SdfPath("/foo"), SdfPath(""));

            evl = MatchEval { after };
            TF_AXIOM(after == SdfPathExpression::Everything());
            TF_AXIOM(evl.Match(SdfPath("/foo/bar")));
            TF_AXIOM(evl.Match(SdfPath("/baz")));
        }
    }

    {
        // Check constancy wrt prefix relations.
        auto eval = MatchEval { SdfPathExpression("/prefix/path//") };

        TF_AXIOM(!eval.Match(SdfPath("/prefix")));
        TF_AXIOM(!eval.Match(SdfPath("/prefix")).IsConstant());
        TF_AXIOM(eval.Match(SdfPath("/prefix/path")));
        TF_AXIOM(eval.Match(SdfPath("/prefix/path")).IsConstant());
        TF_AXIOM(!eval.Match(SdfPath("/prefix/wrong")));
        TF_AXIOM(eval.Match(SdfPath("/prefix/wrong")).IsConstant());
    }
}


static void
TestSearch()
{
    // Super simple predicate library for paths for testing.
    auto predLib = GetBasicPredicateLib();

    // Paths must follow a depth-first traversal order.
    SdfPathVector paths;
    for (char const *pathStr: {
            "/",
            "/World",
            "/World/anim",
            "/World/anim/chars",
            "/World/anim/chars/Mike",
            "/World/anim/chars/Mike/geom",
            "/World/anim/chars/Mike/geom/body_sbdv",
            "/World/anim/chars/Mike/geom/body_sbdv.points",
            "/World/anim/chars/Sully",
            "/World/anim/chars/Sully/geom",
            "/World/anim/chars/Sully/geom/body_sbdv",
            "/World/anim/chars/Sully/geom/body_sbdv.points",
            "/World/anim/sets",
            "/World/anim/sets/Bedroom",
            "/World/anim/sets/Bedroom/Furniture",
            "/World/anim/sets/Bedroom/Furniture/Bed",
            "/World/anim/sets/Bedroom/Furniture/Desk",
            "/World/anim/sets/Bedroom/Furniture/Chair",
            "/Foo",
            "/Foo/geom",
            "/Foo/geom/foo",
            "/Foo/geom/foo/bar",
            "/Foo/geom/foo/bar/foo",
            "/Foo/geom/foo/bar/foo/bar",
            "/Foo/geom/foo/bar/foo/bar/foo",
            "/Foo/geom/foo/bar/foo/bar/foo/bar"
        }) {
        paths.push_back(SdfPath(pathStr));
    }

    // Same set of paths above, but skip the `/` path.
    SdfPathVector pathsNoRoot { std::next(paths.begin()), paths.end() };

    auto testSearchWithPaths = [&predLib](
        SdfPathVector const &paths,
        std::string const &exprStr,
        std::vector<std::string> const &expected) {

        auto eval = SdfMakePathExpressionEval(
            SdfPathExpression(exprStr), predLib);
        auto search = eval.MakeIncrementalSearcher(PathIdentity {});

        auto getSearchMatches = [&](bool skipConstantSubtrees) {
            std::vector<std::string> searchMatches;
            SdfPath constantMatchPrefix;
            SdfPath constantNoMatchPrefix;
            for (SdfPath const &p: paths) {
                if (!constantMatchPrefix.IsEmpty() &&
                    p.HasPrefix(constantMatchPrefix)) {
                    searchMatches.push_back(p.GetAsString());
                    if (!skipConstantSubtrees) {
                        auto result = search.Next(p);
                        TF_AXIOM(result && result.IsConstant());
                    }
                }
                else if (!constantNoMatchPrefix.IsEmpty() &&
                    p.HasPrefix(constantNoMatchPrefix)) {
                    if (!skipConstantSubtrees) {
                        auto result = search.Next(p);
                        TF_AXIOM(!result && result.IsConstant());
                    }
                }
                else {
                    auto result = search.Next(p);
                    if (result) {
                        searchMatches.push_back(p.GetAsString());
                        if (result.IsConstant()) {
                            constantMatchPrefix = p;
                        }
                    }
                    else {
                        if (result.IsConstant()) {
                            constantNoMatchPrefix = p;
                        }
                    }
                }
            }
            return searchMatches;
        };

        auto searchMatchesNoSkip = getSearchMatches(false);
        auto searchMatchesSkip = getSearchMatches(true);
        
        if (searchMatchesNoSkip != expected) {
            TF_FATAL_ERROR("No-skip incremental search for '%s' yielded "
                           "unexpected results.\n"
                           "Expected:\n"
                           "  %s\n"
                           "Actual:\n"
                           "  %s\n",
                           exprStr.c_str(),
                           TfStringJoin(expected, "\n  ").c_str(),
                           TfStringJoin(searchMatchesNoSkip, "\n  ").c_str());
        }

        if (searchMatchesSkip != expected) {
            TF_FATAL_ERROR("Skip incremental search for '%s' yielded "
                           "unexpected results.\n"
                           "Expected:\n"
                           "  %s\n"
                           "Actual:\n"
                           "  %s\n",
                           exprStr.c_str(),
                           TfStringJoin(expected, "\n  ").c_str(),
                           TfStringJoin(searchMatchesSkip, "\n  ").c_str());
        }

        std::vector<std::string> matchMatches;
        for (SdfPath const &p: paths) {
            if (eval.Match(p, PathIdentity {})) {
                matchMatches.push_back(p.GetAsString());
            }
        }
        if (matchMatches != searchMatchesNoSkip) {
            TF_FATAL_ERROR("Incremental search for '%s' inconsistent with "
                           "individual Match()es.\n"
                           "Search Results:\n"
                           "  %s\n"
                           "Match Results:\n"
                           "  %s\n",
                           exprStr.c_str(),
                           TfStringJoin(searchMatchesNoSkip, "\n  ").c_str(),
                           TfStringJoin(matchMatches, "\n  ").c_str());
        }
    };
    
    auto testSearch = [&testSearchWithPaths, &paths](
        std::string const &exprStr,
        std::vector<std::string> const &expected) {
        return testSearchWithPaths(paths, exprStr, expected);
    };
    
    testSearch("/World",
               { "/World" });

    testSearch("/World/anim/*",
               { "/World/anim/chars",
                 "/World/anim/sets" });

    testSearch("/Foo/g*m/foo/bar",
               { "/Foo/geom/foo/bar" });

    testSearch("/Foo/g*m//foo/bar/foo",
               { "/Foo/geom/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar/foo" });

    testSearch("/Foo/g*m//foo//foo/bar/foo",
               { "/Foo/geom/foo/bar/foo/bar/foo" });

    testSearch("/Foo/g*m/foo//foo/bar",
               { "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar" });

    testSearch("//Foo//foo/bar",
               { "/Foo/geom/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar" });
    
    testSearch("//geom/body_sbdv",
               { "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully/geom/body_sbdv" });

    testSearch("//chars//",
               { "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Mike/geom/body_sbdv.points",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/chars/Sully/geom/body_sbdv.points" });

    testSearch("/World/anim/chars//",
               { "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Mike/geom/body_sbdv.points",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/chars/Sully/geom/body_sbdv.points" });
    
    testSearch("//{isPropertyPath}",
               { "/World/anim/chars/Mike/geom/body_sbdv.points",
                 "/World/anim/chars/Sully/geom/body_sbdv.points" });

    testSearch("//chars/*/geom/body_sbdv //Bed",
               { "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets/Bedroom/Furniture/Bed" });

    testSearch("//*sbdv",
               { "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully/geom/body_sbdv" });

    testSearch("/World//chars//geom/*sbdv",
               { "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully/geom/body_sbdv" });

    testSearch("//*e",
               { "/World/anim/chars/Mike",
                 "/World/anim/sets/Bedroom/Furniture" });

    // Prims named 'geom' that aren't descendant to a 'Sully'
    testSearch("//geom - //Sully//",
               { "/World/anim/chars/Mike/geom",
                 "/Foo/geom" });

    // Prims named 'geom' under a 'chars' or under a 'Foo'
    testSearch("//chars//geom //Foo//geom",
               { "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Sully/geom",
                 "/Foo/geom" });
    
    testSearch("//",
               { "/",
                 "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Mike/geom/body_sbdv.points",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/chars/Sully/geom/body_sbdv.points",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair",
                 "/Foo",
                 "/Foo/geom",
                 "/Foo/geom/foo",
                 "/Foo/geom/foo/bar",
                 "/Foo/geom/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar" });

    testSearch("//*",
               { "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair",
                 "/Foo",
                 "/Foo/geom",
                 "/Foo/geom/foo",
                 "/Foo/geom/foo/bar",
                 "/Foo/geom/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar" });

    testSearch("//{isPrimPath}",
               { "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair",
                 "/Foo",
                 "/Foo/geom",
                 "/Foo/geom/foo",
                 "/Foo/geom/foo/bar",
                 "/Foo/geom/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar" });

    testSearch("/World//{isPrimPath}",
               { "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair" });

    testSearch("//*{isPrimPath}",
               { "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair",
                 "/Foo",
                 "/Foo/geom",
                 "/Foo/geom/foo",
                 "/Foo/geom/foo/bar",
                 "/Foo/geom/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar" });

    testSearchWithPaths(pathsNoRoot, "//",
               { "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Mike/geom/body_sbdv.points",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/chars/Sully/geom/body_sbdv.points",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair",
                 "/Foo",
                 "/Foo/geom",
                 "/Foo/geom/foo",
                 "/Foo/geom/foo/bar",
                 "/Foo/geom/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar" });

    testSearchWithPaths(pathsNoRoot, "//*",
               { "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair",
                 "/Foo",
                 "/Foo/geom",
                 "/Foo/geom/foo",
                 "/Foo/geom/foo/bar",
                 "/Foo/geom/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar" });

    testSearchWithPaths(pathsNoRoot, "//{isPrimPath}",
               { "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair",
                 "/Foo",
                 "/Foo/geom",
                 "/Foo/geom/foo",
                 "/Foo/geom/foo/bar",
                 "/Foo/geom/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar" });

    testSearchWithPaths(pathsNoRoot, "//{isPrimPath}//{isPrimPath}",
               { "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair",
                 "/Foo",
                 "/Foo/geom",
                 "/Foo/geom/foo",
                 "/Foo/geom/foo/bar",
                 "/Foo/geom/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar"
               });

    testSearchWithPaths(pathsNoRoot, "/World//{isPrimPath}//{isPrimPath}",
               { "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair" });

    testSearchWithPaths(pathsNoRoot, "/World/anim//{capital}//{isPrimPath}",
               { "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair" });

    testSearchWithPaths(pathsNoRoot, "//*{isPrimPath}",
               { "/World",
                 "/World/anim",
                 "/World/anim/chars",
                 "/World/anim/chars/Mike",
                 "/World/anim/chars/Mike/geom",
                 "/World/anim/chars/Mike/geom/body_sbdv",
                 "/World/anim/chars/Sully",
                 "/World/anim/chars/Sully/geom",
                 "/World/anim/chars/Sully/geom/body_sbdv",
                 "/World/anim/sets",
                 "/World/anim/sets/Bedroom",
                 "/World/anim/sets/Bedroom/Furniture",
                 "/World/anim/sets/Bedroom/Furniture/Bed",
                 "/World/anim/sets/Bedroom/Furniture/Desk",
                 "/World/anim/sets/Bedroom/Furniture/Chair",
                 "/Foo",
                 "/Foo/geom",
                 "/Foo/geom/foo",
                 "/Foo/geom/foo/bar",
                 "/Foo/geom/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar",
                 "/Foo/geom/foo/bar/foo/bar/foo",
                 "/Foo/geom/foo/bar/foo/bar/foo/bar" });
}

static void
TestPathPattern()
{
    SdfPathPattern pat;

    TF_AXIOM(!pat);
    TF_AXIOM(!pat.HasTrailingStretch());
    TF_AXIOM(pat.GetPrefix().IsEmpty());
    TF_AXIOM(pat.CanAppendChild({})); // Can append stretch.
    TF_AXIOM(pat.AppendChild({}));
    TF_AXIOM(pat == SdfPathPattern::EveryDescendant());
    TF_AXIOM(pat.HasTrailingStretch());
    TF_AXIOM(pat.GetPrefix() == SdfPath::ReflexiveRelativePath());
    TF_AXIOM(!pat.HasLeadingStretch());

    // Set prefix to '/', should become Everything().
    pat.SetPrefix(SdfPath::AbsoluteRootPath());
    TF_AXIOM(pat == SdfPathPattern::Everything());
    TF_AXIOM(pat.HasLeadingStretch());
    TF_AXIOM(pat.HasTrailingStretch());

    // Remove trailing stretch, should become just '/'
    pat.RemoveTrailingStretch();
    TF_AXIOM(!pat.HasLeadingStretch());
    TF_AXIOM(!pat.HasTrailingStretch());
    TF_AXIOM(pat.GetPrefix() == SdfPath::AbsoluteRootPath());
    TF_AXIOM(pat.GetComponents().empty());

    // Add some components.
    pat.AppendChild("foo").AppendChild("bar").AppendChild("baz");
    // This should have modified the prefix path, rather than appending matching
    // components.
    TF_AXIOM(pat.GetPrefix() == SdfPath("/foo/bar/baz"));

    pat.AppendStretchIfPossible().AppendProperty("prop");

    // Appending a property to a pattern with trailing stretch has to append a
    // prim wildcard '*'.
    TF_AXIOM(pat.IsProperty());
    TF_AXIOM(pat.GetComponents().size() == 3);
    TF_AXIOM(pat.GetComponents()[0].text.empty());
    TF_AXIOM(pat.GetComponents()[1].text == "*");
    TF_AXIOM(pat.GetComponents()[2].text == "prop");

    TF_AXIOM(pat.GetText() == "/foo/bar/baz//*.prop");

    // Can't append children or properties to property patterns.
    TF_AXIOM(!pat.CanAppendChild("foo"));
    TF_AXIOM(!pat.CanAppendProperty("foo"));

    pat.RemoveTrailingComponent();
    TF_AXIOM(pat.GetText() == "/foo/bar/baz//*");
    pat.RemoveTrailingComponent();
    TF_AXIOM(pat.GetText() == "/foo/bar/baz//");
    pat.RemoveTrailingComponent();
    TF_AXIOM(pat.GetText() == "/foo/bar/baz");
    pat.RemoveTrailingComponent(); // No more trailing components, only prefix.
    TF_AXIOM(pat.GetText() == "/foo/bar/baz");
}

static void
TestErrors()
{
    auto expectBad = [](std::string const &exprTxt) {
        SdfPathExpression badExpr(exprTxt);
        if (!badExpr.IsEmpty()) {
            TF_FATAL_ERROR("Expected '%s' to produce the empty expression",
                           exprTxt.c_str());
        }
        if (badExpr.GetParseError().empty()) {
            TF_FATAL_ERROR("Expected parsing '%s' to yield a parse error",
                           exprTxt.c_str());
        }
    };

    fprintf(stderr, "=== Expected errors =======\n");

    expectBad("/foo///");
    expectBad("-");
    expectBad("- /foo");
    expectBad("-/foo");
    expectBad("/foo-");
    expectBad("/foo/-");
    expectBad("/foo/-/bar");
    
    fprintf(stderr, "=== End expected errors ===\n");
}

static void
TestDeepNesting()
{
    // Parsing must not recurse per group, and implied unions and implied ands
    // must not re-parse nested groups.  'open(i)' returns the text that opens
    // group i.
    auto nested = [](auto const &open, std::string const &atom,
                     size_t depth) {
        std::string s;
        for (size_t i = 0; i != depth; ++i) {
            s += open(i);
        }
        return s + atom + std::string(depth, ')');
    };
    auto paren = [](size_t) { return std::string("("); };
    auto complement = [](size_t) { return std::string("~("); };
    auto impliedUnion = [](size_t i) { return TfStringPrintf("/a%zu (", i); };
    auto impliedAnd = [](size_t i) { return TfStringPrintf("a%zu not (", i); };

    const size_t deep = 100000;
    TF_AXIOM(SdfPathExpression(nested(paren, "/a", deep)) ==
             SdfPathExpression("/a"));
    TF_AXIOM(SdfPathExpression(nested(complement, "/a", deep)) ==
             SdfPathExpression("/a"));
    // Depth 40 took exponential time before implied union and implied and
    // stopped re-parsing nested groups.
    SdfPathExpression unions = SdfPathExpression::MakeAtom(SdfPath("/z"));
    for (size_t i = 40; i-- != 0; ) {
        unions = SdfPathExpression::MakeOp(
            SdfPathExpression::ImpliedUnion,
            SdfPathExpression::MakeAtom(SdfPath(TfStringPrintf("/a%zu", i))),
            std::move(unions));
    }
    TF_AXIOM(SdfPathExpression(nested(impliedUnion, "/z", 40)) == unions);
    TF_AXIOM(SdfPathExpression("//{" + nested(paren, "a", deep) + "}") ==
             SdfPathExpression("//{a}"));
    using FnCall = SdfPredicateExpression::FnCall;
    auto call = [](std::string const &name) {
        return SdfPredicateExpression::MakeCall(
            FnCall { FnCall::BareCall, name, {} });
    };
    SdfPredicateExpression ands = call("z");
    for (size_t i = 40; i-- != 0; ) {
        ands = SdfPredicateExpression::MakeOp(
            SdfPredicateExpression::ImpliedAnd,
            call(TfStringPrintf("a%zu", i)),
            SdfPredicateExpression::MakeNot(std::move(ands)));
    }
    TF_AXIOM(SdfPredicateExpression(nested(impliedAnd, "z", 40)) == ands);
    TF_AXIOM(SdfPathExpression("//{" + nested(impliedAnd, "z", 40) + "}") ==
             SdfPathExpression("//{" + ands.GetText() + "}"));

    // A left-deep chain alternating '-' and '+' prints with nested groups,
    // and must parse back.
    SdfPathExpression chain("/W");
    for (int i = 0; i != 20000; ++i) {
        chain = SdfPathExpression::MakeOp(
            i % 2 ? SdfPathExpression::Union : SdfPathExpression::Difference,
            std::move(chain),
            SdfPathExpression::MakeAtom(SdfPath(TfStringPrintf("/W/c%d", i))));
    }
    TF_AXIOM(SdfPathExpression(chain.GetText()) == chain);

    // Unclosed groups are still errors at depth.
    fprintf(stderr, "=== Expected errors =======\n");
    std::string unclosed = nested(paren, "/a", 1000);
    unclosed.pop_back();
    TF_AXIOM(SdfPathExpression(unclosed).GetParseError().find(
                 "expected ')' to close expression group") !=
             std::string::npos);

    // So are unmatched closes.
    for (char const *bad: { "/a)", "(/a))", "(/a) /b)" }) {
        TF_AXIOM(!SdfPathExpression(bad).GetParseError().empty());
    }
    for (char const *bad: { "a)", "(a))", "(a) b)" }) {
        TF_AXIOM(!SdfPredicateExpression(bad).GetParseError().empty());
    }
    fprintf(stderr, "=== End expected errors ===\n");
}

static void
TestErrorMessages()
{
    auto expectError = [](std::string const &exprTxt,
                          std::string const &expectedMsg) {
        SdfPathExpression expr(exprTxt);
        if (!expr.IsEmpty()) {
            TF_FATAL_ERROR("Expected '%s' to produce the empty expression",
                           exprTxt.c_str());
        }
        std::string const &err = expr.GetParseError();
        if (err.empty()) {
            TF_FATAL_ERROR("Expected parsing '%s' to yield a parse error",
                           exprTxt.c_str());
        }
        if (err.find(expectedMsg) == std::string::npos) {
            TF_FATAL_ERROR("Parsing '%s' produced error:\n  %s\n"
                           "Expected it to contain:\n  %s",
                           exprTxt.c_str(), err.c_str(),
                           expectedMsg.c_str());
        }
    };

    fprintf(stderr, "=== Expected error messages =======\n");

    // Path expression level errors.
    expectError("/foo &",  "expected path expression after operator");
    expectError("/foo +",  "expected path expression after operator");
    expectError("/foo - ", "expected path expression after operator");
    expectError("(/foo",   "expected ')' to close expression group");
    expectError("()",      "expected path expression after '('");
    expectError("/foo)",   "expected end of path expression");
    expectError("%:",      "expected identifier");
    expectError("%/",      "expected expression reference path after '/'");

    // Path pattern level errors.
    expectError("/foo/",        "expected path pattern element");
    expectError("/foo/bar.",    "expected property pattern element after '.'");
    expectError("/foo/{unclosed", "expected '}' to close predicate expression");
    expectError("/[abc",        "expected ']' to close bracket class");

    // Predicate expression level errors.
    expectError("/foo{a and}",  "expected predicate expression after operator");
    expectError("/foo{bar(}",   "expected ')' to close function call");

    fprintf(stderr, "=== End expected error messages ===\n");
}


int
main(int argc, char **argv)
{
    TestBasics();
    TestSearch();
    TestPathPattern();
    TestErrors();
    TestErrorMessages();
    TestDeepNesting();

    printf(">>> Test SUCCEEDED\n");
    return 0;
}

