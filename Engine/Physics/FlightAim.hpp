#pragma once
#include "Physics/FixedWing.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>

namespace ge::physics {
// A world-space nose bearing in degrees, with a conventional mouse optical-plane input.
struct FlightAim {
    double heading{},pitch{};

    void align(const FixedWing& plane){
        heading=wrap(plane.heading);
        pitch=plane.pitch;
        previousHeading_=heading;
        turnRate_=0.;
        sampled_=true;
        lateralHeld_=pitchHeld_=rollout_=false;
        mouseYaw_=mousePitch_=false;
    }

    [[nodiscard]] math::Vec3 direction() const{
        const double yaw=heading*rad,elevation=pitch*rad;
        return {std::sin(yaw)*std::cos(elevation),std::sin(elevation),-std::cos(yaw)*std::cos(elevation)};
    }

    bool move(const FixedWing& plane,math::Vec3 right,math::Vec3 up,math::Vec3 front,
              double verticalFovDeg,double dx,double dy,int sensitivity,bool invert){
        if(plane.failed || !(verticalFovDeg>0. && verticalFovDeg<179.) ||
           !std::isfinite(dx) || !std::isfinite(dy) || (dx==0. && dy==0.)) return false;
        if(!normalize(right) || !normalize(up) || !normalize(front) ||
           std::abs(math::dot(right,up))>1.e-6 || std::abs(math::dot(right,front))>1.e-6 ||
           std::abs(math::dot(up,front))>1.e-6 || math::dot(math::cross(right,front),up)<.999999) return false;

        const auto aim=direction();
        const double depth=math::dot(aim,front);
        double x=0.,y=0.;
        if(depth>=.66){
            x=math::dot(aim,right)/depth;
            y=math::dot(aim,up)/depth;
        }else{
            // Recenter the tangent plane on the old aim once it leaves the main field.
            // Transport the camera axes so roll still determines screen right and up.
            const auto axis=math::cross(front,aim);
            auto transport=[&](math::Vec3 v){
                if(depth<-.999999) return up*(2.*math::dot(up,v))-v;
                const auto cross=math::cross(axis,v);
                return v+cross+math::cross(axis,cross)*(1./(1.+depth));
            };
            right=transport(right);
            up=transport(up);
            front=aim;
        }
        const double gain=.0001*std::clamp(sensitivity,25,250)*std::tan(verticalFovDeg*rad*.5);
        auto ray=front+right*(x+dx*gain)+up*(y+(invert?dy:-dy)*gain);
        if(!normalize(ray)) return false;
        const double rawHeading=std::atan2(ray.x,-ray.z)/rad;
        const double rawPitch=std::atan2(ray.y,std::hypot(ray.x,ray.z))/rad;
        const double turn=delta(plane.heading,heading)+delta(heading,rawHeading);
        const double nextHeading=wrap(plane.heading+std::clamp(turn,-145.,145.));
        const double nextPitch=std::clamp(rawPitch,-14.,plane.type()==1?15.:18.);
        mouseYaw_ |= std::abs(delta(heading,nextHeading))>1.e-10;
        mousePitch_ |= std::abs(nextPitch-pitch)>1.e-10;
        if(mouseYaw_) rollout_=false;
        const bool moved=nextHeading!=heading || nextPitch!=pitch;
        heading=nextHeading;
        pitch=nextPitch;
        return moved;
    }

    [[nodiscard]] FlightInput follow(const FixedWing& plane,FlightInput keys,double dt){
        keys.roll=axis_value(keys.roll);
        keys.pitch=axis_value(keys.pitch);
        if(plane.failed || !(dt>0.) || !std::isfinite(dt)) return keys;
        const double measured=sampled_?delta(previousHeading_,plane.heading)/dt:0.;
        turnRate_=std::lerp(turnRate_,std::clamp(measured,-90.,90.),1.-std::exp(-dt*12.));
        previousHeading_=wrap(plane.heading);
        sampled_=true;

        keys.rudder=axis_value(keys.rudder);
        const bool manualYaw=keys.roll!=0. || keys.rudder!=0. || std::abs(plane.pedal())>.01;
        const bool manualPitch=keys.pitch!=0.;
        const bool settled=std::abs(plane.bank)<=.5 && std::abs(plane.yaw_rate())<.25 &&
            std::abs(plane.roll_rate())<1. && std::abs(plane.sideslip())<.15;
        if(manualYaw){
            heading=wrap(plane.heading);
            rollout_=false;
        }else if(lateralHeld_ && !mouseYaw_){
            heading=wrap(plane.heading);
            rollout_=!plane.grounded && !settled;
        }
        if(rollout_){
            heading=wrap(plane.heading);
            if(plane.grounded || settled) rollout_=false;
        }
        if(manualPitch || (pitchHeld_ && !mousePitch_)) pitch=plane.pitch;
        lateralHeld_=manualYaw;
        pitchHeld_=manualPitch;
        mouseYaw_=mousePitch_=false;

        const double error=delta(plane.heading,heading);

        if(plane.grounded){
            if(!manualYaw){
                const double steering=26.*std::min(plane.speed/9.,1.)/(1.+plane.speed/32.);
                keys.roll=steering>.01?axis_value((1.5*error-.18*turnRate_)/steering):0.;
            }
            // A static or near-level sight target must not override automatic rotation.
            if(!manualPitch) keys.pitch=pitch>3.2?std::min(pitch/11.,1.):0.;
            return keys;
        }

        const double indicated=plane.equivalent_speed();
        if(!manualYaw && !rollout_){
            const double maxBank=std::min(plane.bank_limit()*.82,plane.type()==1?30.:plane.type()==4?27.:interceptor(plane.type())?52.:34.);
            // Do not chase the momentary nose swing against aileron input.
            // Preview the turn carried by bank, including the roll-out lag.
            const double coordinated=9.81*std::tan(plane.bank*rad)/std::max(plane.speed,36.)/rad;
            const double courseError=delta(plane.heading+.8*plane.sideslip(),heading);
            const double desiredTurn=.92*courseError-.57*std::lerp(coordinated,turnRate_,.16);
            const double bank=std::clamp(std::atan(desiredTurn*rad*std::max(plane.speed,36.)/9.81)/rad,-maxBank,maxBank);
            const double authority=std::clamp(indicated/(plane.rotation_speed()*.83),0.,1.);
            keys.roll=authority>.01?axis_value(bank/(plane.bank_limit()*authority)):0.;
        }
        if(!manualPitch) keys.pitch=pitch_input(plane);
        return keys;
    }

    [[nodiscard]] std::string encode() const{
        std::string value="FA1";
        for(double number:{heading,pitch,previousHeading_,turnRate_}) append(value,number);
        for(bool flag:{sampled_,lateralHeld_,pitchHeld_,rollout_,mouseYaw_,mousePitch_}) append(value,int(flag));
        return value;
    }

    void decode(const std::string& text){
        require(!text.empty() && text.size()<=256);
        Read fields{text};
        require(fields.token()=="FA1");
        FlightAim next;
        next.heading=fields.number<double>();
        next.pitch=fields.number<double>();
        next.previousHeading_=fields.number<double>();
        next.turnRate_=fields.number<double>();
        next.sampled_=fields.flag();
        next.lateralHeld_=fields.flag();
        next.pitchHeld_=fields.flag();
        next.rollout_=fields.flag();
        next.mouseYaw_=fields.flag();
        next.mousePitch_=fields.flag();
        require(next.heading>=0. && next.heading<360. && next.pitch>=-24. && next.pitch<=28. &&
                next.previousHeading_>=0. && next.previousHeading_<360. &&
                next.turnRate_>=-90. && next.turnRate_<=90.);
        require(next.sampled_ || (next.previousHeading_==0. && next.turnRate_==0. &&
                !next.lateralHeld_ && !next.pitchHeld_ && !next.rollout_));
        require(!next.rollout_ || !next.lateralHeld_);
        require(next.encode()==text);
        *this=next;
    }

private:
    static void require(bool valid){
        if(!valid) throw std::invalid_argument("Invalid mouse flight target state");
    }

    struct Read {
        std::string_view input;
        std::string_view token(){
            require(!input.empty() && input.front()!=' ');
            const auto separator=input.find(' ');
            const auto value=input.substr(0,separator);
            input.remove_prefix(separator==input.npos?input.size():separator+1);
            return value;
        }
        template<class T> T number(){
            const auto field=token();
            const auto end=field.data()+field.size();
            T value{};
            const auto result=std::from_chars(field.data(),end,value);
            require(result.ec==std::errc{} && result.ptr==end);
            return value;
        }
        bool flag(){
            const int value=number<int>();
            require(value==0 || value==1);
            return value==1;
        }
    };

    template<class T> static void append(std::string& output,T value){
        char buffer[64];
        const auto result=std::to_chars(buffer,buffer+sizeof(buffer),value);
        if(result.ec!=std::errc{}) throw std::runtime_error("Could not encode flight aim");
        output.push_back(' ');
        output.append(buffer,result.ptr);
    }

    static constexpr double rad=std::numbers::pi_v<double>/180.;
    double previousHeading_{},turnRate_{};
    bool sampled_{},lateralHeld_{},pitchHeld_{},rollout_{},mouseYaw_{},mousePitch_{};

    static double wrap(double input){
        const double result=std::fmod(input,360.);
        const double positive=result<0.?result+360.:result;
        return positive>=360.?0.:positive;
    }
    static double delta(double from,double to){return std::remainder(to-from,360.);}
    static double axis_value(double value){return std::isfinite(value)?std::clamp(value,-1.,1.):0.;}
    static bool normalize(math::Vec3& v){
        const double length=std::hypot(v.x,v.y,v.z);
        if(!std::isfinite(length) || length<1.e-12) return false;
        v=v*(1./length);
        return true;
    }

    [[nodiscard]] double pitch_input(const FixedWing& plane) const{
        // FixedWing takes an equivalent path-angle command. Undo its trim contribution
        // and path-angle feedback to make the world target refer to the nose, not climb rate.
        const double gamma=std::atan2(plane.vertical,plane.speed)/rad;
        const double trim=plane.neutral_alpha();
        const double requested=gamma+std::clamp(pitch-gamma-trim,-11.,12.)/.74;
        return axis_value(requested/(requested>=0.?(interceptor(plane.type())?22.:15.):10.));
    }
};
}
