#pragma once

#include "../../i_common/mem_file.h"

#include "../../i_common/graph_vertex.h"
#include <string>
#include <vector>

class DataGraph
{
    std::string Name;

    std::vector<GraphVertex> MinGraph;
    std::vector<GraphVertex> MaxGraph;

    // The value of a graph at its time; past the last vertex it is 0
    static float At(const std::vector<GraphVertex> &graph, float Time);
    // The time in the graph's units: seconds, or per cent of the lifetime for a relative graph
    float GraphTime(float Time, float LifeTime) const;

    bool bRelative;
    bool bNegative;

  public:
    // constructor / destructor
    DataGraph();
    virtual ~DataGraph();

    // Set / get can be negative values in the graph or not
    void SetNegative(bool _bNegative);
    bool GetNegative() const;

    // Set / get relative schedule or not
    void SetRelative(bool _bRelative);
    bool GetRelative() const;

    // Get value (Current time, Random factor [0..1])
    float GetValue(float Time, float LifeTime, float K_rand) const;
    float GetRandomValue(float Time, float LifeTime) const;

    // Set the "default"
    void SetDefaultValue(float MaxValue, float MinValue);

    void Load(MemFile *File);
    void Write(MemFile *File);

    void SetName(const char *szName);
    const char *GetName() const;

};
