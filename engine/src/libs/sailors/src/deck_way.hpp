// The shortest way over the points of a deck.
#pragma once

#include <vector>

struct DeckStep
{
    int to;
    float length;
};

// The steps from each point.
using DeckSteps = std::vector<std::vector<DeckStep>>;

struct DeckWay
{
    std::vector<int> points; // from the start to the goal, both included; empty: there is no way
    float length = 0.0f;
};

[[nodiscard]] DeckWay FindDeckWay(const DeckSteps &steps, int from, int to);
