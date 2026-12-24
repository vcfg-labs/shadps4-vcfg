<!--
SPDX-FileCopyrightText: 2024 shadPS4 Emulator Project
SPDX-FileCopyrightText: 2026 VCFG contributors
SPDX-License-Identifier: GPL-2.0-or-later
-->

# Contributing

Thank you for helping. This fork exists to run GoldHEN plugins, mainly [VCFG](https://github.com/vcfg-labs/vcfg), in shadPS4.

## Where to send a change

| Change | Where |
|---|---|
| GoldHEN support, `vcfg-l2/` scripts, emulator fixes a plugin needs | Here |
| General emulator fixes and features | [Upstream shadPS4](https://github.com/shadps4-emu/shadPS4). Read their contribution rules first. |
| The VCFG plugin or app | [vcfg-labs/vcfg](https://github.com/vcfg-labs/vcfg) |

## Report a problem

Open an issue with:

- the commit you built (`git rev-parse HEAD`);
- the full `run.sh` command;
- the title ID and the plugin version;
- the log from the output folder;
- for `--gpu` runs, your GPU and Mesa version.

Check the same game without plugins (`--no-goldhen` and no `--prx`). Tell us if the problem is still there.
Remove personal data, such as user names in paths, from logs.

## Send a pull request

1. Fork the repository and create a branch from `main`.
2. Keep the change small and about one thing. Do not reformat code you did not change: it makes upstream updates harder.
3. Build it with `./vcfg-l2/build.sh` and run at least one title with `./vcfg-l2/run.sh`.
4. In the pull request, say what changed, why, and what you tested.

## Rules

- **No copyrighted files.** Never add games, firmware, keys, decrypted binaries or code from leaked SDKs, in commits or in issues.
- **No hacks for one game or one shader.** Fix the emulated behavior.
- **Off by default.** Code that exists only for GoldHEN plugins must do nothing unless `SHADPS4_GOLDHEN=1`.
- **Say when you used AI.** Tell us in the pull request what it was used for. You must understand and be able to explain every line.
- **License.** Your contribution is licensed under GPL-2.0-or-later. New files need an SPDX header. Do not copy code from this repository into the MIT-licensed VCFG repository.

# Style guidelines

The code style is the same as in upstream shadPS4. Format C++ files with `clang-format`; the settings are in `src/.clang-format`.

## General Rules

* Line width is typically 100 characters. Please do not use 80-characters.
* Don't ever introduce new external dependencies into Core
* Don't use any platform specific code in Core
* Use namespaces often
* Avoid the use of C-style casts and instead prefer C++-style static_cast and reinterpret_cast. Try to avoid using dynamic_cast. Never use const_cast except for when dealing with external const-incorrect APIs.

## Naming Rules

* Functions: `PascalCase`
* Variables: `lower_case_underscored. Prefix with g_ if global.`
* Classes: `PascalCase`
* Files and Directories: `lower_case_underscored`
* Namespaces: `PascalCase`, `_` may also be used for clarity (e.g. `ARM_InitCore`)

# Indentation/Whitespace Style

Follow the indentation/whitespace style shown below. Do not use tabs, use 4-spaces instead.

# Comments

* For regular comments, use C++ style (//) comments, even for multi-line ones.
* For doc-comments (Doxygen comments), use /// if it's a single line, else use the /** */ style featured in the example. Start the text on the second line, not the first containing /**.
* For items that are both defined and declared in two separate files, put the doc-comment only next to the associated declaration. (In a header file, usually.) Otherwise, put it next to the implementation. Never duplicate doc-comments in both places.

```c++
// Includes should be sorted lexicographically
// STD includes first
#include <array>
#include <map>
#include <memory>

// then, library includes
#include <nihstro/shared_binary.h>

// finally, shadps4 includes
#include "common/math_util.h"
#include "common/vector_math.h"

// each major module is separated
#include "video_core/pica.h"
#include "video_core/video_core.h"

namespace Example {

// Namespace contents are not indented

// Declare globals at the top (better yet, don't use globals at all!)
int g_foo{}; // {} can be used to initialize types as 0, false, or nullptr
char* g_some_pointer{}; // Pointer * and reference & stick to the type name, and make sure to initialize as nullptr!

/// A colorful enum.
enum class SomeEnum {
    Red,   ///< The color of fire.
    Green, ///< The color of grass.
    Blue,  ///< Not actually the color of water.
};

/**
 * Very important struct that does a lot of stuff.
 * Note that the asterisks are indented by one space to align to the first line.
 */
struct Position {
    // Always initialize member variables!
    int x{};
    int y{};
};

// Use "typename" rather than "class" here
template <typename T>
void FooBar() {
    const std::string some_string{"prefer uniform initialization"};

    const std::array<int, 4> some_array{
        5,
        25,
        7,
        42,
    };

    if (note == the_space_after_the_if) {
        CallAFunction();
    } else {
        // Use a space after the // when commenting
    }

    // Place a single space after the for loop semicolons, prefer pre-increment
    for (int i = 0; i != 25; ++i) {
        // This is how we write loops
    }

    DoStuff(this, function, call, takes, up, multiple,
            lines, like, this);

    if (this || condition_takes_up_multiple &&
        lines && like && this || everything ||
        alright || then) {

        // Leave a blank space before the if block body if the condition was continued across
        // several lines.
    }

    // No indentation for case labels
    switch (var) {
    case 1: {
        const int case_var{var + 3};
        DoSomething(case_var);
        break;
    }
    case 3:
        DoSomething(var);
        return;
    default:
        // Yes, even break for the last case
        break;
    }
}

} // namespace Example
```
