#include "Test.hpp"
#include "Renderer/Graph.hpp"
using ge::render::Graph;
TEST(graph,topology_culling_and_waits){
    Graph g({"file"});
    g.add({"Tone",{"lit"},{"frame"},[]{}});
    g.add({"Unused",{"file"},{"thumbnail"},[]{}});
    g.add({"Shade",{"base","lut"},{"lit"},[]{}});
    g.add({"Load",{"file"},{"base"},[]{},Graph::Queue::copy});
    g.add({"Filter",{"base"},{"lut"},[]{},Graph::Queue::compute});
    auto plan=g.compile({"frame"});
    CHECK(plan.order==std::vector<size_t>({3,4,2,0}));
    CHECK(plan.waits.size()==3);
}
TEST(graph,hazards){
    auto reject=[](Graph g){test::throws<std::invalid_argument>([&]{g.compile({"out"});});};
    Graph g;
    g.add({"A",{"mid"},{"out"},[]{}});reject(g);
    g.add({"B",{"out"},{"mid"},[]{}});reject(g);
    Graph dup;
    dup.add({"A",{},{"out"},[]{}});
    dup.add({"B",{},{"out"},[]{}});reject(dup);
    Graph self;
    self.add({"A",{"out"},{"out"},[]{}});reject(self);
    Graph unused;
    unused.add({"A",{},{"out"},[]{}});
    unused.add({"B",{"missing"},{"discard"},[]{}});reject(unused);
}
