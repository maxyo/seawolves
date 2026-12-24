#include "deck_way.hpp"

#include <algorithm>
#include <functional>
#include <limits>
#include <queue>
#include <utility>

DeckWay FindDeckWay(const DeckSteps &steps, int from, int to)
{
    const auto count = static_cast<int>(steps.size());
    if (from < 0 || from >= count || to < 0 || to >= count)
        return {};

    std::vector<float> length(count, std::numeric_limits<float>::infinity());
    std::vector<int> before(count, -1);
    using Reached = std::pair<float, int>;
    std::priority_queue<Reached, std::vector<Reached>, std::greater<>> next;
    length[from] = 0.0f;
    next.emplace(0.0f, from);
    while (!next.empty())
    {
        const auto [walked, point] = next.top();
        next.pop();
        if (point == to)
            break;
        if (walked > length[point])
            continue;
        for (const auto &step : steps[point])
        {
            const float there = walked + step.length;
            if (there >= length[step.to])
                continue;
            length[step.to] = there;
            before[step.to] = point;
            next.emplace(there, step.to);
        }
    }
    if (length[to] == std::numeric_limits<float>::infinity())
        return {};

    DeckWay way{{}, length[to]};
    for (int point = to; point >= 0; point = before[point])
        way.points.push_back(point);
    std::ranges::reverse(way.points);
    return way;
}
