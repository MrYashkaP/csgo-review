#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <span>

namespace skeet::resolver_v2 {
// Source-owned model. No game offsets, memory access, animation mutation or
// server-truth claims belong in this layer.
enum class Basis : std::uint8_t { cold, ambiguous, supported, stale, invalid, related };
inline const char* basis_name(Basis basis) noexcept {
    switch (basis) {
    case Basis::cold:return "cold-start";
    case Basis::ambiguous:return "ambiguous";
    case Basis::supported:return "matched-support";
    case Basis::stale:return "stale-or-unconfirmed";
    case Basis::related:return "related-motion-prior";
    default:return "invalid";
    }
}
struct Decision {
    std::uint8_t candidate = 0;
    float support = 0;
    bool informed = false;
    bool exploring = false;
    Basis basis = Basis::cold;
    float effective_hits = 0;
    float margin = 0;
    std::uint64_t revision = 0;
};
struct SupportBucket { std::uint64_t issued=0,confirmed=0,unconfirmed=0,excluded=0; };
struct Diagnostics {
    std::uint64_t accepted_hits=0,accepted_fires=0,accepted_rays=0;
    std::uint64_t duplicates=0,alignments=0,cache_hits=0,cache_misses=0,history_resets=0;
    std::array<std::uint64_t,9> outcomes{};
    std::array<SupportBucket,10> support_buckets{};
};
// A reconciled shot outcome is not itself a geometrically identified pose.
// spread: the impact ray missed the aimed pose's stored hitboxes, so the miss
// says nothing about which pose was right. Only unconfirmed counts against a pose.
enum class Outcome : std::uint8_t {
    confirmed, unconfirmed, obstructed, origin_mismatch, death, replaced, expired, other_target, spread
};
inline constexpr unsigned outcome_count = 9;
struct Policy {
    float half_life = 4;
    float retention = 8;
    float minimum_hits = 2.5f;
    float minimum_support = .65f;
    float minimum_margin = .2f;
    float confirmation_grace = .25f;
    float ray_retention = 2;
};
// Evidence that follows one player across deaths and dormancy. Rounds last
// minutes, so support fades over ~45 s and is dropped after 4 minutes.
inline constexpr Policy cross_life_policy{45.f, 240.f, 2.5f, .65f, .2f, .25f, 2.f};

// A bounded event ledger replaces mutable vote counters. Selection is a pure
// reduction over observations at the requested time; rendering cannot add
// evidence. Hits, fire events and unconfirmed impact hints have distinct types.
class Model {
    enum class Kind : std::uint8_t { hit, fire, ray };
    struct Event {
        std::int32_t command = -1;
        float time = 0;
        std::uint8_t mask = 0;
        Kind kind = Kind::hit;
        std::array<float,7> poses{};
        unsigned count=0;
        std::uint64_t epoch=0;
        bool has_poses=false;
    };
    struct Context {
        std::array<Event, 192> events{};
        std::size_t size = 0;
        float latest_time = 0;
        std::int32_t latest_fire = -1;
        unsigned count = 0;
        std::array<float,7> pose_identity{};
        bool has_pose_identity=false;
        std::uint64_t epoch=0;
    };
    struct Summary {
        std::array<float, 7> hits{}, trials{}, hit_time{};
        std::array<std::int32_t, 7> hit_command{};
        std::array<unsigned, 7> unanswered{};
        std::uint8_t penalized = 0;
        float total = 0;
        std::array<float,7> unique_hits{};
    };
    struct Cache {
        Summary value{};
        std::uint64_t revision=0;
        float time=0;
        unsigned count=0;
        bool valid=false;
    };
    mutable std::array<Cache,16> caches_{};
    mutable Diagnostics diagnostics_{};
    mutable std::uint64_t revision_=1;
    struct Seen {
        std::array<std::int32_t,64> commands{};
        std::size_t size=0;
        bool contains(std::int32_t command) const noexcept {
            for (std::size_t i=0;i<size;++i) if (commands[i]==command) return true;
            return size==commands.size() && command<=*std::min_element(commands.begin(),commands.end());
        }
        void remember(std::int32_t command) noexcept {
            if (size<commands.size()) commands[size++]=command;
            else *std::min_element(commands.begin(),commands.end())=command;
        }
    };
    // Event identity belongs to the target lifecycle, not a mutable pose set.
    // Geometry/context resets must never make an old event new again.
    std::array<Seen,3> seen_{};
    struct Resolution { std::int32_t command=-1; Outcome outcome=Outcome::unconfirmed; };
    std::array<Resolution,128> resolutions_{};
    std::size_t resolution_next_=0;
    struct Prediction { std::int32_t command=-1; unsigned bucket=0; int outcome=-1; };
    std::array<Prediction,128> predictions_{};
    std::size_t prediction_next_=0;
    static unsigned outcome_column(Outcome outcome) noexcept {
        return outcome==Outcome::confirmed ? 0 : outcome==Outcome::unconfirmed ? 1 : 2;
    }
    void score_prediction(std::int32_t command,Outcome outcome) noexcept {
        for (auto& p:predictions_) if (p.command==command) {
            auto& bin=diagnostics_.support_buckets[p.bucket];
            auto counter=[&](unsigned column)->std::uint64_t& {
                return column==0 ? bin.confirmed : column==1 ? bin.unconfirmed : bin.excluded;
            };
            if (p.outcome>=0) --counter(unsigned(p.outcome));
            p.outcome=int(outcome_column(outcome));++counter(unsigned(p.outcome));return;
        }
    }
    bool resolved_without_pose_failure(std::int32_t command) const noexcept {
        for (const auto& r:resolutions_)
            if (r.command==command) return r.outcome!=Outcome::unconfirmed;
        return false;
    }
    Policy policy_{};
    std::uintptr_t identity_=0;
    mutable float clock_=-1.f;
    mutable std::mutex mutex_;
    mutable std::array<Context, 16> contexts_{};
    // A clock that runs backwards by over a second (map change, reconnect) starts
    // a new timeline. Shifted tick bases move it by at most a quarter second.
    void rebase_clock_locked(float now) const noexcept {
        if (clock_>=0 && now+1.f<clock_) {
            contexts_={};caches_={};++revision_;++diagnostics_.history_resets;clock_=now;
            return;
        }
        clock_=std::max(clock_,now);
    }
    static bool valid(unsigned context, unsigned count, float time) noexcept {
        return context < 16 && count >= 3 && count <= 7 &&
               std::isfinite(time) && time >= 0;
    }
    bool append(unsigned context, unsigned count, Event event,float arrival=-1,std::span<const float> captured={}) noexcept {
        if (arrival<0) arrival=event.time;
        if (!valid(context,count,event.time) || event.command < 0 || !event.mask ||
            event.mask >= (1u << count) || !std::isfinite(arrival) || arrival<event.time ||
            arrival-event.time>policy_.retention) return false;
        if (!captured.empty()) {
            if (captured.size()!=count) return false;
            for (float pose:captured) if (!std::isfinite(pose)) return false;
        }
        std::lock_guard lock(mutex_);
        auto& identity=seen_[unsigned(event.kind)];
        if (identity.contains(event.command)) {++diagnostics_.duplicates;return false;}
        auto& state = contexts_[context];
        if (arrival < state.latest_time) return false;
        if (arrival-state.latest_time>policy_.retention) state.size=0;
        event.count=count;
        event.epoch=state.epoch;
        event.has_poses=!captured.empty() || (state.has_pose_identity && state.count==count);
        if (!captured.empty()) std::copy(captured.begin(),captured.end(),event.poses.begin());
        else if (event.has_poses) event.poses=state.pose_identity;
        for (std::size_t i=0; i<state.size; ++i)
            if (state.events[i].kind==event.kind && state.events[i].command==event.command)
                return false;
        if (event.kind==Kind::fire && event.command<=state.latest_fire) return false;
        if (state.size==state.events.size()) {
            auto oldest=std::min_element(state.events.begin(),state.events.end(),
                [](const Event& a,const Event& b){return a.command<b.command;});
            if (event.command<=oldest->command) return false;
            *oldest=event;
        } else state.events[state.size++]=event;
        state.latest_time=arrival;
        if (!state.has_pose_identity) state.count=count;
        if (event.kind==Kind::fire) state.latest_fire=event.command;
        identity.remember(event.command);
        ++revision_;
        if (event.kind==Kind::hit) ++diagnostics_.accepted_hits;
        else if (event.kind==Kind::fire) ++diagnostics_.accepted_fires;
        else ++diagnostics_.accepted_rays;
        return true;
    }
    static std::uint8_t destinations(const Event& event,unsigned source,const Context& state,unsigned count) noexcept {
        if (!event.has_poses || !state.has_pose_identity)
            return event.count==count && event.epoch==state.epoch ? std::uint8_t(1u<<source) : 0;
        // Fire trials schedule coverage, not pose truth. If the ordered set is
        // unchanged, retain the actual fired slot even when yaw signatures tie.
        if (event.kind==Kind::fire && event.count==count &&
            std::equal(event.poses.begin(),event.poses.begin()+count,state.pose_identity.begin()))
            return std::uint8_t(1u<<source);

        float closest=9.f;
        std::uint8_t mask=0;
        for (unsigned c=0;c<count;++c) {
            const float distance=std::fabs(std::remainder(event.poses[source]-state.pose_identity[c],360.f));
            if (distance>8.f) continue;
            if (distance<closest-1e-4f) {closest=distance;mask=std::uint8_t(1u<<c);}
            else if (std::fabs(distance-closest)<=1e-4f) mask|=std::uint8_t(1u<<c);
        }
        return mask;
    }
    Summary summarize(const Context& state,float now,unsigned count) const noexcept {
        Summary out;
        out.hit_command.fill(-1);
        if (state.count!=count || now<state.latest_time || now-state.latest_time>policy_.retention)
            return out;
        std::array<std::uint8_t,192> mapped{};
        std::array<float,192> weights{};
        std::array<float,7> last_geometry{};
        std::array<std::uint8_t,7> geometry_map{};
        unsigned last_count=0;
        bool map_ready=false;
        Kind last_kind=Kind::hit;
        for (std::size_t i=0;i<state.size;++i) {
            const auto& event=state.events[i];
            const float age=now-event.time;
            if (age<0 || age>policy_.retention) continue;
            const float w=weights[i]=std::exp2(-age/policy_.half_life);
            const unsigned sources=std::popcount(unsigned(event.mask));
            const bool physical=event.has_poses && state.has_pose_identity;
            if (physical && (!map_ready || last_kind!=event.kind || last_count!=event.count ||
                !std::equal(event.poses.begin(),event.poses.begin()+event.count,last_geometry.begin()))) {
                for (unsigned source=0;source<event.count;++source)
                    geometry_map[source]=destinations(event,source,state,count);
                last_geometry=event.poses;last_count=event.count;last_kind=event.kind;map_ready=true;
            }
            for (unsigned source=0;source<event.count;++source) if (event.mask&(1u<<source)) {
                const auto mask=physical ? geometry_map[source] : destinations(event,source,state,count);
                mapped[i]|=mask;
                if (!mask || event.kind!=Kind::hit) continue;
                // Preserve the original ambiguity budget. Losing one branch
                // never upgrades a multi-pose hit into a unique observation.
                const float represented=w/float(sources);
                const float share=represented/float(std::popcount(unsigned(mask)));
                out.total+=represented;
                for (unsigned c=0;c<count;++c) if (mask&(1u<<c)) {
                    out.hits[c]+=share;
                    if (sources==1 && std::popcount(unsigned(mask))==1) out.unique_hits[c]+=share;
                    if (event.command>out.hit_command[c]) {
                        out.hit_command[c]=event.command;out.hit_time[c]=event.time;
                    }
                }
            }
            if (event.kind==Kind::fire && mapped[i])
                for (unsigned c=0;c<count;++c) if (mapped[i]&(1u<<c))
                    out.trials[c]+=w/float(std::popcount(unsigned(mapped[i])));
        }
        for (unsigned c=0;c<count;++c) {
            std::array<std::int32_t,3> recent{-1,-1,-1};
            for (std::size_t i=0;i<state.size;++i) {
                const auto& event=state.events[i];
                if (!(weights[i]>0) || !(mapped[i]&(1u<<c))) continue;
                if (event.kind==Kind::fire && now-event.time>=policy_.confirmation_grace &&
                    !resolved_without_pose_failure(event.command)) {
                    auto smallest=std::min_element(recent.begin(),recent.end());
                    *smallest=std::max(*smallest,event.command);
                }
                if (event.kind==Kind::ray && !resolved_without_pose_failure(event.command) &&
                    now-event.time<policy_.ray_retention &&
                    event.command>out.hit_command[c] && event.command>=state.latest_fire)
                    out.penalized|=std::uint8_t(1u<<c);
            }
            for (auto command:recent) if (command>out.hit_command[c]) ++out.unanswered[c];
        }
        return out;
    }
    Summary summary(unsigned context,float now,unsigned count) const noexcept {
        auto& cached=caches_[context];
        if (cached.valid && cached.revision==revision_ && cached.time==now && cached.count==count) {
            ++diagnostics_.cache_hits;return cached.value;
        }
        ++diagnostics_.cache_misses;
        cached={summarize(contexts_[context],now,count),revision_,now,count,true};
        return cached.value;
    }

public:
    bool resolve_shot(std::int32_t command, Outcome outcome) noexcept {
        if (command<0 || unsigned(outcome)>=outcome_count) return false;
        std::lock_guard lock(mutex_);
        for (auto& r:resolutions_) if (r.command==command) {
            // Late matched hurt can supersede uncertainty, never vice versa.
            if (r.outcome==outcome || r.outcome==Outcome::confirmed) return false;
            if (outcome!=Outcome::confirmed && r.outcome!=Outcome::unconfirmed) return false;
            r.outcome=outcome;score_prediction(command,outcome);++diagnostics_.outcomes[unsigned(outcome)];++revision_;return true;
        }
        resolutions_[resolution_next_++%resolutions_.size()]={command,outcome};
        score_prediction(command,outcome);
        ++diagnostics_.outcomes[unsigned(outcome)];++revision_;return true;
    }
    // Candidate IDs are array positions, not immutable physical angles. A
    // changed movement-fit branch must not inherit a hit streak for an old pose.
    bool align_candidates(std::uint8_t context,std::span<const float> poses,float now) const noexcept {
        if (!valid(context,unsigned(poses.size()),now)) return false;
        for (float pose:poses) if (!std::isfinite(pose)) return false;
        std::lock_guard lock(mutex_);
        rebase_clock_locked(now);
        auto& state=contexts_[context];
        if (now<state.latest_time) return false;
        bool changed=state.count!=poses.size() || !state.has_pose_identity;
        for (std::size_t i=0;i<poses.size();++i)
            changed=changed || std::fabs(std::remainder(poses[i]-state.pose_identity[i],360.f))>1e-4f;
        if (changed) {
            ++state.epoch;
            // Compatibility observations made before the first geometry bind
            // stay indexed for this initial epoch only; they cannot migrate.
            if (!state.has_pose_identity)
                for (std::size_t i=0;i<state.size;++i) state.events[i].epoch=state.epoch;
            std::copy(poses.begin(),poses.end(),state.pose_identity.begin());
            state.has_pose_identity=true;
            ++revision_;++diagnostics_.alignments;
        }
        state.count=unsigned(poses.size());
        return true;
    }
    bool observe(std::uint8_t context,std::uint8_t mask,std::int32_t command,
                 float now,unsigned count=3) noexcept {
        return append(context,count,{command,now,mask,Kind::hit});
    }
    bool record_trial(std::uint8_t context,std::uint8_t candidate,std::int32_t command,
                      float now,unsigned count=3) noexcept {
        if (candidate>=count || candidate>=7) return false;
        return append(context,count,{command,now,std::uint8_t(1u<<candidate),Kind::fire});
    }
    bool observe_unconfirmed_ray(std::uint8_t context,std::uint8_t mask,
                                 std::int32_t command,float now,unsigned count=3) noexcept {
        return append(context,count,{command,now,mask,Kind::ray});
    }
    bool observe_at(std::uint8_t context,std::uint8_t mask,std::int32_t command,
                    float arrival,float shot_time,unsigned count=3) noexcept {
        return append(context,count,{command,shot_time,mask,Kind::hit},arrival);
    }
    bool record_trial_at(std::uint8_t context,std::uint8_t candidate,std::int32_t command,
                         float arrival,float shot_time,unsigned count=3) noexcept {
        if (candidate>=count || candidate>=7) return false;
        return append(context,count,{command,shot_time,std::uint8_t(1u<<candidate),Kind::fire},arrival);
    }
    bool observe_geometry_at(std::uint8_t context,std::uint8_t mask,std::int32_t command,
                             float arrival,float shot_time,std::span<const float> poses) noexcept {
        return append(context,unsigned(poses.size()),{command,shot_time,mask,Kind::hit},arrival,poses);
    }
    bool trial_geometry_at(std::uint8_t context,std::uint8_t candidate,std::int32_t command,
                           float arrival,float shot_time,std::span<const float> poses) noexcept {
        if (candidate>=poses.size() || candidate>=7) return false;
        return append(context,unsigned(poses.size()),{command,shot_time,std::uint8_t(1u<<candidate),Kind::fire},arrival,poses);
    }
    bool ray_geometry(std::uint8_t context,std::uint8_t mask,std::int32_t command,
                      float now,std::span<const float> poses) noexcept {
        return append(context,unsigned(poses.size()),{command,now,mask,Kind::ray},now,poses);
    }
    Diagnostics diagnostics() const noexcept {std::lock_guard lock(mutex_);return diagnostics_;}
    void set_policy(const Policy& policy) noexcept {
        std::lock_guard lock(mutex_);
        const auto& p=policy_;
        if (p.half_life==policy.half_life && p.retention==policy.retention &&
            p.minimum_hits==policy.minimum_hits && p.minimum_support==policy.minimum_support &&
            p.minimum_margin==policy.minimum_margin && p.confirmation_grace==policy.confirmation_grace &&
            p.ray_retention==policy.ray_retention) return;
        policy_=policy;caches_={};++revision_;
    }
    // Binds the evidence to one entity. A different entity in the same slot
    // clears pose history; event identities stay so old shots cannot replay.
    bool bind_identity(std::uintptr_t identity) noexcept {
        std::lock_guard lock(mutex_);
        if (identity_==identity) return false;
        const bool previous=identity_!=0;
        identity_=identity;
        if (previous) {contexts_={};caches_={};++revision_;++diagnostics_.history_resets;}
        return true;
    }
    bool note_prediction(std::uint8_t context,std::span<const float> poses,
                         std::uint8_t candidate,std::int32_t command,float now) noexcept {
        if (!valid(context,unsigned(poses.size()),now) || candidate>=poses.size() || command<0) return false;
        const auto decision=select(context,candidate,now,unsigned(poses.size()));
        std::lock_guard lock(mutex_);
        const auto& current=contexts_[context];
        if (decision.revision!=revision_ || decision.candidate!=candidate || !current.has_pose_identity ||
            current.count!=poses.size() || !std::equal(poses.begin(),poses.end(),current.pose_identity.begin()) ||
            !std::isfinite(decision.support)) return false;
        for (const auto& p:predictions_) if (p.command==command) return false;
        const unsigned bucket=std::min(9u,unsigned(std::clamp(decision.support,0.f,1.f)*10.f));
        predictions_[prediction_next_++%predictions_.size()]={command,bucket,-1};
        ++diagnostics_.support_buckets[bucket].issued;
        for (const auto& r:resolutions_) if (r.command==command) {score_prediction(command,r.outcome);break;}
        return true;
    }
    void reset_history() noexcept {
        std::lock_guard lock(mutex_);
        contexts_={};caches_={};++revision_;++diagnostics_.history_resets;
        // A network-history reset must not make a deferred shot new again.
    }
    void reset() noexcept {std::lock_guard lock(mutex_);contexts_={};seen_={};caches_={};resolutions_={};resolution_next_=0;predictions_={};prediction_next_=0;diagnostics_={};++revision_;}
    std::uint8_t consensus_mask(std::uint8_t context,float now,unsigned count=3) const noexcept {
        if (count<3 || count>7) return 0;
        const auto all=std::uint8_t((1u<<count)-1u);
        if (!valid(context,count,now)) return all;
        std::lock_guard lock(mutex_);
        const auto data=summary(context,now,count);
        float best=0;
        for (unsigned c=0;c<count;++c) best=std::max(best,data.hits[c]);
        if (best<.25f || data.total<policy_.minimum_hits) return all;
        std::uint8_t mask=0;
        for (unsigned c=0;c<count;++c)
            if (data.hits[c]>=best*.5f) mask|=std::uint8_t(1u<<c);
        if (std::popcount(unsigned(mask))==1)
            for (unsigned c=0;c<count;++c) if ((mask&(1u<<c)) && data.unique_hits[c]<policy_.minimum_hits)
                return all;
        return mask ? mask : all;
    }
    Decision select(std::uint8_t context,std::uint8_t fallback,float now,
                    unsigned count=3) const noexcept {
        if (!valid(context,count,now)) {
            Decision invalid;invalid.basis=Basis::invalid;return invalid;
        }
        std::lock_guard lock(mutex_);
        const auto data=summary(context,now,count);
        const unsigned prior=fallback%count;
        unsigned best=prior;
        for (unsigned c=0;c<count;++c) if (data.hits[c]>data.hits[best]) best=c;
        float second=0;
        for (unsigned c=0;c<count;++c) if (c!=best) second=std::max(second,data.hits[c]);
        const float denominator=3.f+data.total;
        const float support=(3.f/float(count)+data.hits[best])/denominator;
        const float margin=(data.hits[best]-second)/denominator;
        const bool stale=(data.penalized&(1u<<best)) ||
            (data.unanswered[best]>=3 && now-data.hit_time[best]>=policy_.confirmation_grace);
        const bool distinct=data.hits[best]>second+.25f;
        const bool informed=data.unique_hits[best]>=policy_.minimum_hits &&
            support>=policy_.minimum_support && margin>=policy_.minimum_margin;
        if (!stale && ((data.total<policy_.minimum_hits && distinct) || informed))
            return {std::uint8_t(best),support,informed,false,Basis::supported,data.total,margin,revision_};
        unsigned selected=prior;
        const auto cost=[&](unsigned c) {
            return data.trials[c]+((data.penalized&(1u<<c)) ? 4.f : 0.f);
        };
        for (unsigned offset=1;offset<count;++offset) {
            const unsigned c=(prior+offset)%count;
            if (cost(c)+.05f<cost(selected)) selected=c;
        }
        // Transfer only a scheduling prior between paired expanded motion
        // contexts. It never contributes hits, support or consensus certainty.
        if (count==7 && context<6 && data.total==0 &&
            std::all_of(data.trials.begin(),data.trials.begin()+count,[](float v){return v==0;})) {
            constexpr unsigned related[]{2,4,0,5,1,3};
            const auto& source=contexts_[related[context]];
            const auto& current=contexts_[context];
            if (source.has_pose_identity && current.has_pose_identity && source.count==7) {
                const auto prior_data=summary(related[context],now,7);
                float strongest=policy_.minimum_hits;
                unsigned transferred=selected;
                bool unique=false;
                for (unsigned s=0;s<7;++s) if (prior_data.unique_hits[s]>=strongest &&
                    !(prior_data.penalized&(1u<<s)) && prior_data.unanswered[s]<3) {
                    float closest=8.f;unsigned match=0,matches=0;
                    for (unsigned c=0;c<7;++c) {
                        const float distance=std::fabs(std::remainder(source.pose_identity[s]-current.pose_identity[c],360.f));
                        if (distance<closest-1e-4f) {closest=distance;match=c;matches=1;}
                        else if (std::fabs(distance-closest)<=1e-4f) ++matches;
                    }
                    if (matches==1) {strongest=prior_data.unique_hits[s];transferred=match;unique=true;}
                }
                if (unique) return {std::uint8_t(transferred),1.f/7.f,false,transferred!=prior,
                                     Basis::related,0,0,revision_};
            }
        }
        return {std::uint8_t(selected),(3.f/float(count)+data.hits[selected])/denominator,
                false,selected!=prior,stale ? Basis::stale : data.total>0 ? Basis::ambiguous : Basis::cold,
                data.total,margin,revision_};
    }
};
} // namespace skeet::resolver_v2
