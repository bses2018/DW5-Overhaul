#pragma once

// Engine fixes taken over from the Dynasty Warriors 6 overhaul, one module per file.
// Every one has its own switch and leaves the game as it is while that is off.
namespace dw5::engine {

// In DllMain, after the ini is read and before the game makes its window.
void AtLoad();
// From Proxy_DirectInput8Create, before device::Install.
void Install();

}  // namespace dw5::engine
