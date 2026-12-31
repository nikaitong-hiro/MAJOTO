#pragma once
#include "Core/Math.hpp"
#include "Physics/AircraftLoad.hpp"
#include <array>
#include <string>

namespace ge::physics {
// Normalized travel shared by the strip solver and articulated mesh.
// Su-27 maneuver/landing travel ratio comes from the two mesh tracks.
// The incidence schedule is game tuning, not a flight-manual control law.
[[nodiscard]] constexpr double su27Leading(double flaps,double alphaDegrees){
    const double t=(alphaDegrees-5.)/11.;
    const double u=t<=0.?0.:t>=1.?1.:t*t*(3.-2.*t);
    const double maneuver=.63*u;
    return flaps>maneuver?flaps:maneuver;
}
struct FlightInput {
    double power{},pitch{},roll{};
    bool brake{};
    double rudder{}; // signed pedal demand, positive right
    double filmMM{}; // transient, sampled at the paved contact
};

// Normalized lever and delivered thrust, with a separately lagged drag area
// for a windmilling engine. Stations are numbered left to right from 1.
struct JetEngine {
    double lever{},spool{},windmill{};
    bool offline{};
    double reheat{}; // delivered augmentation, normalized per engine
};
struct AirData {
    // Ideal dry air and calibrated, zero-error pitot/static instruments. SI units.
    double kelvin{},pressure{},density{},sound{},mach{},dynamic{},impact{},equivalent{},calibrated{};
    [[nodiscard]] static AirData sample(double altitude,double speed);
};
struct Propulsion {
    double gross{},drag{},yaw{}; // N, N, N m (positive nose right)
    [[nodiscard]] double net() const{return gross-drag;}
};

struct SurfaceState {
    double aileron{},elevator{},rudder{}; // right roll, nose up, nose right
    std::array<double,4> phase{}; // visual revolutions since start, modulo one
};

// Half-wing stations run from root to tip. SI units, degrees for angles.
// Lift/drag are positive up/aft in each strip's local wind axes.
struct WingStrip {
    double y{},area{},speed{},alpha{},edge{},separation{},lift{},drag{},flapLift{},rollLift{};
    math::Vec3 force{}; // forward, right, down
};
struct WingLoads {
    static constexpr int count=8;
    std::array<WingStrip,count> left{},right{};
    double flapLift{},controlRoll{};
    double leftLift{},rightLift{},detachedArea{},area{},roll{},pitch{},yaw{};
    math::Vec3 force{};
    [[nodiscard]] double separated()const{return area>0.?detachedArea/area:0.;}
    [[nodiscard]] double lift()const{return leftLift+rightLift;}
};

// Metres and seconds; +X east, +Y up, clockwise heading from -Z.
// Position is the wheels' ground datum. Throttle is the retained lever setting.
struct FixedWing {
    math::Vec3 position{};
    double speed{},vertical{},heading{},pitch{},bank{},throttle{},gear=1.,flaps=1.;
    bool grounded=true,failed=false;

    void reset(int type,math::Vec3 wheels,double headingDeg=0.,double initialSpeed=0.);
    void reset(int type,math::Vec3 wheels,double headingDeg,double initialSpeed,LoadSheet dispatch);
    [[nodiscard]] const LoadSheet& dispatch() const{return dispatch_;}
    [[nodiscard]] MassProperties mass() const{return detail::distribution(airframes[type_],dispatch_,burned_);}
    [[nodiscard]] double fuel_used() const{return burned_;}
    [[nodiscard]] bool starved() const{return burned_>=dispatch_.fuel();}
    [[nodiscard]] double fuel_flow() const; // kg/s delivered to working engines
    [[nodiscard]] double balance_trim() const{return cgTrim_;} // stabilizer moment coefficient
    [[nodiscard]] double rotation_speed() const;
    [[nodiscard]] double bank_limit() const;
    [[nodiscard]] double neutral_alpha() const;
    [[nodiscard]] WingLoads wing_loads(double terrainHeight=0.,bool neutralRoll=false) const;
    // The +5 degree authored stabilizer pose represents full nose-up trim.
    // Keep the same moment coefficient in the solver, tooling and aircraft.
    [[nodiscard]] double trim_degrees() const{return 5.*(cgTrim_/.40);}
    [[nodiscard]] const SurfaceState& surfaces() const{return surfaces_;}
    // -1 delegates to a training controller. Player selections survive mode
    // changes, pauses, and the departure / approach height thresholds.
    [[nodiscard]] int gear_mode() const{return gearMode_;}
    bool set_gear_mode(int mode);
    [[nodiscard]] int flap_mode() const{return flapMode_;}
    void set_flap_mode(int mode); // -1 automatic, 0 clean, 1 half, 2 full
    void step(FlightInput input,double dt,double terrainHeight,bool runway);
    // Initialization holds airspeed fixed. Weather changes hold inertial velocity fixed.
    void set_wind(double east,double north);
    void update_wind(double east,double north);
    [[nodiscard]] math::Vec3 wind() const{return wind_;}
    [[nodiscard]] math::Vec3 velocity() const;
    [[nodiscard]] double ground_speed() const;
    [[nodiscard]] double track() const;
    [[nodiscard]] double heading_for_track(double course) const;
    [[nodiscard]] double true_speed() const;
    [[nodiscard]] AirData air_data() const{return AirData::sample(position.y,true_speed());}
    [[nodiscard]] double equivalent_speed() const;
    [[nodiscard]] double indicated_speed() const{return air_data().calibrated;}
    [[nodiscard]] double speed_warning() const; // ratio to first applicable game limit
    [[nodiscard]] bool reheat_armed() const{return armed_;}
    [[nodiscard]] bool heat_limited() const{return protected_;}
    [[nodiscard]] double heat() const{return heat_;}
    void arm_reheat(bool enable);
    // Body rates p, q, r in degrees/second. Positive yaw turns the nose right.
    [[nodiscard]] double yaw_rate() const{return yawRate_;}
    [[nodiscard]] double pedal() const{return pedal_;}
    [[nodiscard]] double beta() const;
    // Horizontal course minus nose heading, distinct from body-axis sideslip.
    [[nodiscard]] double pitch_rate() const{return pitchRate_;}
    [[nodiscard]] double roll_rate() const{return rollRate_;}
    [[nodiscard]] double sideslip() const{return airSlip_;}
    [[nodiscard]] double spool() const{return thrust_;}
    [[nodiscard]] int engine_count() const{return station_count(type_);}
    [[nodiscard]] int selected_engine() const{return selected_;} // 0 = linked
    [[nodiscard]] const JetEngine& engine(int station) const;
    [[nodiscard]] std::string_view engine_model() const;
    [[nodiscard]] double available_thrust() const; // per engine, without augmentation, N
    [[nodiscard]] double engine_arm(int station) const; // m to right of centreline
    [[nodiscard]] Propulsion propulsion() const;
    // Diagnostic feed-forward for level cruise only. Never mixed into pilot input.
    [[nodiscard]] FlightInput balance_thrust() const;
    [[nodiscard]] bool engine_out() const;
    void select_engine(int station); // linking puts all levers at their previous mean
    void set_engine_out(int station,bool offline);
    void set_lever(int station,double value); // moves only that lever, selects it

    [[nodiscard]] double spoilers() const{return spoiler_;}
    [[nodiscard]] double trim() const{return flapTrim_;}
    void impact();
    [[nodiscard]] int type() const{return type_;}
    [[nodiscard]] double attack() const;
    [[nodiscard]] bool stalled() const;
    [[nodiscard]] std::string encode() const;
    void decode(const std::string& text);

private:
    int type_{},selected_{},flapMode_=-1,gearMode_=-1;
    SurfaceState surfaces_{};
    LoadSheet dispatch_=airframes[0].standard;
    double burned_{},cgTrim_{},heat_{};
    bool armed_{},protected_{};
    void advance_reheat(double mach,double dt);
    [[nodiscard]] double fuel_flow(double totalLimit,double extra) const;
    std::array<JetEngine,4> engines_{};
    void initialize_engines();
    void advance_engines(double input,double dt);
    [[nodiscard]] double mean(double JetEngine::*field) const;
    [[nodiscard]] bool split_state() const;
    [[nodiscard]] Propulsion propulsion(double totalLimit,double dynamicPressure,double extra) const;
    double thrust_{},groundLockout_{},launchHeight_{};
    bool departing_{},approach_{};
    math::Vec3 wind_{};
    double airSlip_{},wheelSide_{};
    double pitchRate_{},rollRate_{},spoiler_{},flapTrim_{};
    double yawRate_{},pedal_{};
    [[nodiscard]] std::string encode_version(int version) const;
    void integrate(FlightInput input,double dt,double terrainHeight,bool runway);
    void fail(double terrainHeight);
};
}
