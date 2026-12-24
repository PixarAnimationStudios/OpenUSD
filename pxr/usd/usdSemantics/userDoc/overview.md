# Overview

The UsdSemantics schema domain contains schemas for labeling prims with what
they represent, such as a pin on a globe, or whether that pin marks a visited
place. Every prim already has a unique name and path, but labels make it
possible to work with a scene by meaning instead. For example, a tool can
select every pin, or hide the pins for planned trips.

```{note}
One intended application of semantics is for downstream labeling and 
segmentation of renderer output. Use semantics schemas to set meaningful labels 
that can be written to render output as per-pixel identifiers. Render output 
consumers such as machine learning processes and computer vision pipelines can 
use these identifiers to associate rendered pixels with their semantic 
information.

For example, a car model's right front tire could be labeled across two 
taxonomies: `category: ["car", "tire"]` and `position: ["right", "front"]`. 
These labels can be written out to a render via a 
{ref}`RenderVar/AOV <RenderVar>`. A computer vision consumer can then use the
per-pixel identifiers in that output to look up the semantic labels for any 
pixel.
```

To label a prim, apply `SemanticsLabelsAPI` for a taxonomy and author the
labels on that taxonomy's attribute. A taxonomy is a set of labels with a name,
such as `category` for what an object is, `shape` for its shape, or `trip` for
whether a place has been visited. Write the taxonomy's name after the schema's
name, with a colon:

```{code-block} usda
#usda 1.0

def Xform "Paris" (
    prepend apiSchemas = ["SemanticsLabelsAPI:trip"]
)
{
    token[] semantics:labels:trip = ["visited"]
}
```

`SemanticsLabelsAPI` is a multiple-apply API schema. It can be applied to the
same prim more than once, and each application has its own instance name, the
part after the colon. For this schema, the instance name is the taxonomy's
name. Each application adds one attribute, `semantics:labels:<taxonomy>`, which
holds the labels for that taxonomy as a list of tokens.

Labels can be used to:
- Select or filter prims in a DCC tool or pipeline script by what they
represent, not by their path.
- Describe a state that changes over time, such as a trip that is `planned`
and then `visited`.

(usdSemantics_inheritance)=
## Inheritance of Labels

Labels are inherited down the prim hierarchy, much like primvars. Unlike
primvars, a descendant's labels do not override its ancestor's labels. Labels
for the same taxonomy accumulate instead.

```{code-block} usda
#usda 1.0

def Xform "Pin" (
    prepend apiSchemas = ["SemanticsLabelsAPI:category"]
)
{
    token[] semantics:labels:category = ["pin", "marker"]

    def Sphere "Head" (
        prepend apiSchemas = ["SemanticsLabelsAPI:category"]
    )
    {
        token[] semantics:labels:category = ["head"]
    }

    def Cone "Tip" (
        prepend apiSchemas = ["SemanticsLabelsAPI:category"]
    )
    {
        token[] semantics:labels:category = ["tip", "point"]
    }
}
```

Each prim has two sets of labels for a taxonomy:
- Direct labels are the labels authored on the prim itself. `/Pin/Head` has
the single direct label `head`, and `/Pin/Tip` has the direct labels `tip`
and `point`.
- Inherited labels are the direct labels plus the labels of every
ancestor. `/Pin/Head` has the inherited labels `head`, `marker` and `pin`,
and `/Pin/Tip` has the inherited labels `marker`, `pin`, `point` and `tip`.

To compute either set for a taxonomy, use `UsdSemanticsLabelsQuery`. Its
`ComputeUniqueDirectLabels` and `ComputeUniqueInheritedLabels` methods return
the labels in sorted order. To test for one label, use `HasDirectLabel` or
`HasInheritedLabel`. A query caches its results, so make a new query when the
stage changes.

(usdSemantics_taxonomies)=
## Taxonomies and Comparison to Model Hierarchy

Model hierarchy (`kind`) is a strict taxonomy that helps find the "important"
prims in a scene, and a prim has at most one `kind`. `SemanticsLabelsAPI` can
be applied to a prim once for each taxonomy, and each taxonomy can hold several
labels.

```{code-block} usda
#usda 1.0

def Xform "Paris" (
    # Only one kind may be specified
    kind = "component"
    # Multiple taxonomies may be specified
    prepend apiSchemas = ["SemanticsLabelsAPI:category", "SemanticsLabelsAPI:trip"]
)
{
    # Multiple labels may be specified per taxonomy
    token[] semantics:labels:category = ["pin", "marker"]
    token[] semantics:labels:trip = ["visited", "favorite"]
}
```

(usdSemantics_time_varying_labels)=
## Time-Varying Labels

To describe a state that changes over time, author time samples on the labels
attribute.

```{code-block} usda
#usda 1.0
(
    startTimeCode = 0
    endTimeCode = 200
)

def Xform "Lima" (
    prepend apiSchemas = ["SemanticsLabelsAPI:trip"]
)
{
    token[] semantics:labels:trip.timeSamples = {
        0: ["planned"],
        # The trip happens at time code 100
        100: ["visited"],
    }
}
```

Labels can be queried at a single time code or over an interval, such as a
shutter window. A query over the interval `[Start, Stop]` merges the labels
from every time sample authored in the interval with the labels that hold at
`Start`. In the example above, `/Lima` has the `trip` labels `planned` and
`visited` over the interval `[50, 150]`.

Those two labels seem to conflict, because the trip happened during the
interval. Code that queries over intervals should handle several states at
once, or query only at single time codes.

(usdSemantics_filtering)=
## Filtering and Selection by Label

The following scene is a globe with pins for three trips. The pin is defined
once, as the `_Pin` class, and each city's pin inherits it. Every pin is
labeled in the `category` taxonomy, each of its parts in the `shape` taxonomy,
and each city in the `trip` taxonomy.

```{code-block} usda
#usda 1.0
(
    defaultPrim = "World"
    upAxis = "Y"
)

class Xform "_Pin" (
    prepend apiSchemas = ["SemanticsLabelsAPI:category"]
)
{
    token[] semantics:labels:category = ["pin", "marker"]

    def Sphere "Head" (
        prepend apiSchemas = ["SemanticsLabelsAPI:shape"]
    )
    {
        token[] semantics:labels:shape = ["sphere"]
        double radius = 0.05
        color3f[] primvars:displayColor = [(0.8, 0.1, 0.1)]
        double3 xformOp:translate = (0, 0.45, 0)
        uniform token[] xformOpOrder = ["xformOp:translate"]
    }

    def Cylinder "Needle" (
        prepend apiSchemas = ["SemanticsLabelsAPI:shape"]
    )
    {
        token[] semantics:labels:shape = ["cylinder"]
        double height = 0.3
        double radius = 0.008
        double3 xformOp:translate = (0, 0.25, 0)
        uniform token[] xformOpOrder = ["xformOp:translate"]
    }

    def Cone "Tip" (
        prepend apiSchemas = ["SemanticsLabelsAPI:shape"]
    )
    {
        token[] semantics:labels:shape = ["cone"]
        double height = 0.1
        double radius = 0.02
        # Turn the cone over so that its point touches the globe
        double3 xformOp:translate = (0, 0.05, 0)
        float xformOp:rotateX = 180
        uniform token[] xformOpOrder = ["xformOp:translate", "xformOp:rotateX"]
    }
}

def Xform "World"
{
    def Sphere "Globe" (
        prepend apiSchemas = ["SemanticsLabelsAPI:shape"]
    )
    {
        token[] semantics:labels:shape = ["sphere"]
        double radius = 1
        color3f[] primvars:displayColor = [(0.2, 0.4, 0.8)]
    }

    # Each pin moves to the globe's surface, then turns to its latitude and
    # longitude: rotateXYZ = (90 - latitude, longitude, 0)
    def Xform "Paris" (
        inherits = </_Pin>
        prepend apiSchemas = ["SemanticsLabelsAPI:trip"]
    )
    {
        token[] semantics:labels:trip = ["visited"]
        float3 xformOp:rotateXYZ = (41, 2, 0)
        double3 xformOp:translate = (0, 1, 0)
        uniform token[] xformOpOrder = ["xformOp:rotateXYZ", "xformOp:translate"]
    }

    def Xform "Tokyo" (
        inherits = </_Pin>
        prepend apiSchemas = ["SemanticsLabelsAPI:trip"]
    )
    {
        token[] semantics:labels:trip = ["visited"]
        float3 xformOp:rotateXYZ = (54, 140, 0)
        double3 xformOp:translate = (0, 1, 0)
        uniform token[] xformOpOrder = ["xformOp:rotateXYZ", "xformOp:translate"]
    }

    def Xform "Lima" (
        inherits = </_Pin>
        prepend apiSchemas = ["SemanticsLabelsAPI:trip"]
    )
    {
        token[] semantics:labels:trip = ["planned"]
        float3 xformOp:rotateXYZ = (102, -77, 0)
        double3 xformOp:translate = (0, 1, 0)
        uniform token[] xformOpOrder = ["xformOp:rotateXYZ", "xformOp:translate"]
    }
}
```

To hide the planned trips, find the prims with the direct `trip` label
`planned` and make them invisible. That hides `/World/Lima` and every part of
its pin.

To hide every sphere, find the prims with the direct `shape` label `sphere`.
That hides the globe and the head of every pin.

To filter or select more precisely, combine direct and inherited queries. For
example, to select the head of every pin, find the prims with the direct
`shape` label `sphere` that also have the inherited `category` label `pin`.
That selects `/World/Paris/Head`, `/World/Tokyo/Head` and `/World/Lima/Head`,
and leaves the globe.

(usdSemantics_relationship_to_other_domains)=
## Relationship to Other Domains

Labels are most often applied to gprims and their ancestor `Scope` and `Xform`
prims. `GeomSubset` prims can also be labeled, and consumers should treat them
as valid targets. For example, a globe mesh can have `Land` and `Ocean` subsets
labeled `land` and `water`.

`Material` prims can be labeled too. In the following scene, the globe is
marble, the pin's head is plastic, and its needle and tip are metal. Each
material is labeled in the `material` taxonomy.

```{code-block} usda
#usda 1.0

def Xform "World"
{
    def Sphere "Globe" (
        prepend apiSchemas = ["MaterialBindingAPI"]
    )
    {
        rel material:binding = </World/Materials/Marble>
    }

    def Xform "Pin" (
        prepend apiSchemas = ["SemanticsLabelsAPI:category"]
    )
    {
        token[] semantics:labels:category = ["pin", "marker"]

        def Sphere "Head" (
            prepend apiSchemas = ["MaterialBindingAPI"]
        )
        {
            rel material:binding = </World/Pin/Materials/Plastic>
        }

        def Cylinder "Needle" (
            prepend apiSchemas = ["MaterialBindingAPI"]
        )
        {
            rel material:binding = </World/Pin/Materials/Metal>
        }

        def Cone "Tip" (
            prepend apiSchemas = ["MaterialBindingAPI"]
        )
        {
            rel material:binding = </World/Pin/Materials/Metal>
        }

        def Scope "Materials"
        {
            def Material "Plastic" (
                prepend apiSchemas = ["SemanticsLabelsAPI:material"]
            )
            {
                token[] semantics:labels:material = ["plastic"]
            }

            def Material "Metal" (
                prepend apiSchemas = ["SemanticsLabelsAPI:material"]
            )
            {
                token[] semantics:labels:material = ["metal", "shiny"]
            }
        }
    }

    def Scope "Materials"
    {
        def Material "Marble" (
            prepend apiSchemas = ["SemanticsLabelsAPI:material"]
        )
        {
            token[] semantics:labels:material = ["marble", "stone"]
        }
    }
}
```

Labels are not resolved across relationships. `/World/Globe` is bound to a
material labeled `marble`, but the globe itself is not labeled `marble`. A
gprim can have several material bindings for different purposes, so do not use
materials to label geometry in general.

Materials are often nested under an asset's root prim, so they inherit that
prim's labels like any other descendant. In the example above,
`/World/Pin/Materials/Metal` has the direct `material` labels `metal` and
`shiny`, and inherits the `category` labels `pin` and `marker`.

Shaders and node graphs can also be labeled for general tagging.