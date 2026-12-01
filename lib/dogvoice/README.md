# The dog's voice

The synthesised dog voice from `apps/dog` (bark, howl, growl, whine, pant, four breeds), one mono voice.
`dog_voice.h` is the interface. An app takes it with, in its `fm1.toml`:

    o2 = ["../../lib/dogvoice/dog_voice.c"]
    include = ["../../lib/dogvoice"]

Used by `apps/dog`, and by `apps/parrot` as a guest the parrot can learn from.
