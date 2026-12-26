#pragma once

// Discord Rich Presence: friends see on Discord that Dynasty Warriors 5 is being played. Off until the player switches it on.
//
// Speaks to the Discord program on this PC over its named pipe and to nobody else; no SDK. What is sent: "In battle" or
// "In the menus", when the game was started, and the number of its process, which Discord asks for. No names, folders or
// save contents. Has a thread of its own, made when it is first switched on, so the game never waits for Discord.
namespace dw5::discord {

// From engine::Install or later (the settings and battle.cpp have to work). Without an application id it does nothing and
// the menu has no row for it.
void Install();
// Around the time the game stands aside for Empires. Any thread.
void InEmpires(bool on);

}  // namespace dw5::discord
