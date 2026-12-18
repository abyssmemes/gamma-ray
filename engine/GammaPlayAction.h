#pragma once
namespace GammaPlay {
// One discriminated, fixed-size request in the same FIFO as scripts and A-Life.
constexpr int nativeRequest=-2;
enum class Action:unsigned { Player, Wallet, Inventory, Health, Item, Magazine, Active, Trigger };
struct Intent { Action action; unsigned id; int value; float scalar; };
}
