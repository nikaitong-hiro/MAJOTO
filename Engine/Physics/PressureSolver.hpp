#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>
namespace ge::physics {
struct WindBatch;
// Staggered grid pressure potential. One layer of zero ghost values around
// each level. Layout order is x-fastest, including the ghosts.
class PressureSolver {
public:
    struct Level {
        std::array<int,3> size{};
        std::span<float> p{};
        std::span<const float> rhs{},inverse{};
        // Optional prediction only. The backend verifies every pressure
        // word against the caller, even if two domains share one solver.
        float scale{1.f};
    };
    struct Join {int outer;std::array<int,4> inner;};
    using Layout=std::vector<Join>;
    // Optional, caller-owned reduction over read-only host data. Runs on
    // this thread before return, never retained by the backend. No device
    // calls are permitted inside it. A rejected call may already have run
    // it; finish() is idempotent so the CPU fallback can always finish it.
    class Reduction {
        void* state;
        void (*job)(void*)noexcept;
    public:
        template<class F>explicit Reduction(F& fn):state(&fn),job([](void* p)noexcept{
            static_assert(noexcept(fn()));(*static_cast<F*>(p))();
        }){}
        Reduction(const Reduction&)=delete;
        void finish()noexcept{if(job){job(state);job=nullptr;}}
    };
    struct Call {
        Level outer,inner;
        std::shared_ptr<const Layout> joins;
        int sweeps;
        bool transient{}; // zero-based constraint solve, never replaces physical history
        Reduction* residual{};
    };
    struct Status {
        std::string adapter,reason;
        std::uint64_t completed{},failed{},uploads{},downloads{},layoutChanges{},coefficientUploads{},dispatches{};
        std::uint64_t warm{},temporary{},rescaled{},sparseWrites{},seedBytes{},rhsBytes{},diagBytes{},linkBytes{};
        std::uint64_t preparations{},scatters{};
        std::uint64_t reductions{};
        double elapsedMs{},stageMs{},submitMs{},waitMs{},readMs{},reductionMs{};
        bool ready{},windReady{};
        std::uint64_t batches{},windSteps{},windFailed{},windDispatches{},windUpload{},windDownload{};
        std::uint64_t windSamples{},windReactions{},windFieldRead{},windSyncs{};
        std::uint64_t windReuse{},windWords{},windSaved{},windEdits{};
        double windStageMs{},windIssueMs{},windWaitMs{},windReadMs{},windContactMs{};
        std::uint64_t windAccounts{};
        double windAccountMs{};

    };
    // A false result leaves both input fields untouched. The caller then
    // executes the same sweeps on the host. No other step may be skipped.
    virtual bool solve(const Call&)noexcept=0;
    // Opt-in. Ordinary pressure-only implementations need no device transport.
    virtual bool windEnabled()const noexcept{return false;}
    virtual bool advanceWind(WindBatch&)noexcept{return false;}
    virtual Status status()const=0;
    virtual ~PressureSolver()=default;
};
}
