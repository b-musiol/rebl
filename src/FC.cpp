/**
 * Failure Combinations for REBL - Library for handling and analysis of
 * REliability BLock diagrams.
 *
 * Author: Bartek Musiol (bmusiol@proton.me)
 *
 * See LICENSE
 */

#include "../include/FC.hpp"
#include "../include/CombinationGenerator.hpp"
#include "Kochs.hpp"
#include <algorithm>
#include <functional>
#include <ranges>
#include <unordered_set>
#include <vector>

using namespace REBL::FailureCombination;

Machine::Machine(
    std::map<std::string, std::vector<int>> &component_instance_map,
    MCSSettings mcs_settings,
    KnoKan::DirectedGraph<int, ComponentData, EmptyP> &rbd)
    : component_instance_map(component_instance_map),
      node_properties(rbd.node_properties), begin(true), cg({})
{ reset(mcs_settings); }

Machine::~Machine() = default;

std::vector<std::string> Machine::next(bool prev_was_sys_fail)
{
    if (prev_was_sys_fail) { known_cuts.push_back(cg.last()); }
    std::vector<std::string> fc = cg.next();

    /**
     * The order at which the combinatorics has to stop. In the size limit this
     * is `max_combination_size` itself, in the probability limit it is derived
     * from `min_probability` by
     * `limit_combinatorics_by_probability()`. Both carry the same meaning: No
     * failure combination of a higher order can meet the limiting condition
     * anymore, so it makes no sense to keep generating.
     */
    unsigned int max_size = use_probability
                                ? max_combination_size_by_probability
                                : max_combination_size;

    /**
     * The `max_size` check is part of this loop condition, because the failure
     * combinations that `fc_ok()` rejects are what drives this loop forward and
     * they do not stop it by themselves. Without it, a single call of `next()`
     * could run through the entire rest of the combinatorics until it finally
     * hits a failure combination that `fc_ok()` accepts.
     */
    while (!fc.empty() && fc.size() <= max_size && !fc_ok(fc))
    {
        fc = cg.next();
    }

    if (fc.empty() || fc.size() > max_size) return {}; // early end

    return fc;
}

static bool contains_subset(
    const std::vector<std::vector<std::string>> &candidates,
    const std::vector<std::string> &target)
{
    const std::unordered_set<std::string> target_set(target.begin(),
                                                     target.end());

    return std::ranges::any_of(candidates, [&](const auto &candidate) {
        return std::all_of(
            candidate.begin(),
            candidate.end(),
            [&](const auto &element) { return target_set.contains(element); });
    });
}

bool Machine::fc_ok(std::vector<std::string> &fc)
{
    /**
     * Conditions to check:
     * - min probability underflown
     * - known min cut is embedded
     * - Any component is ideal
     * Conditions NOT to check
     * - max combination size reached
     */

    // any component is ideal
    for (auto &comp : fc)
    {
        if (node_properties.at(component_instance_map.at(comp).front())
                .get_rel_data()
                .is_ideal())
            return false;
    }

    // min probability underflown
    if (use_probability)
    {
        Kochs::Object fc_reldata;
        bool first = true;
        for (auto &comp : fc)
        {
            auto reldata =
                node_properties.at(component_instance_map.at(comp).front())
                    .get_rel_data();
            if (first)
            {
                first      = false;
                fc_reldata = reldata;
            }
            else fc_reldata = fc_reldata & reldata;
        }
        if (fc_reldata.P() < min_probability) return false;
    }

    // known min cut is embedded
    return !contains_subset(known_cuts, fc);
}

/**
 * The probability of a failure combination is the AND combination of the
 * probabilities of its components. In `Kochs` the AND operator multiplies the
 * probabilities (`P(a & b) == P(a) * P(b)`), so the probability of a failure
 * combination is the product of the probabilities of its components. Since a
 * single component probability is never greater than `1`, adding another
 * component to a failure combination can never make it more probable.
 *
 * This is what makes it possible to limit the combinatorics when limiting by
 * probability, which is the equivalent of what `max_combination_size` does when
 * limiting by combination size. Without it, the combinatorics would always run
 * through all `2^n` combinations, because a failure combination of an
 * arbitrarily high order could always be above `min_probability`.
 *
 * Two limits are derived:
 *
 * 1. A component that is already below `min_probability` on its own can never
 *    be part of a failure combination that reaches `min_probability`, so it
 *    does not need to take part in the combinatorics at all. Such a component
 *    is removed from `components`.
 * 2. The most probable failure combination of a certain order is the one made
 *    up of the most probable components. If that one is below
 *    `min_probability`, every other failure combination of that order is too,
 *    and so is every failure combination of a higher order. The highest order
 *    that is not below `min_probability` yet, is stored in
 *    `max_combination_size_by_probability`.
 *
 * Both limits only take failure combinations out of the combinatorics that
 * `fc_ok()` would have rejected anyway, so `next()` goes on emitting the exact
 * same failure combinations in the exact same order as before. That also keeps
 * the minimality reduction of `next()` intact, which relies on the failure
 * combinations arriving ordered by ascending order.
 */
void Machine::limit_combinatorics_by_probability(
    std::vector<std::string> &components)
{
    // The probability of every single component, parallel to `components`.
    std::vector<double> probabilities;
    probabilities.reserve(components.size());

    for (auto &component : components)
    {
        probabilities.push_back(read_rel_data(component).P());
    }

    /**
     * `Kochs` declares `H * T > 1` as undefined behaviour, but a probability
     * greater than `1` would also break both limits, because then a failure
     * combination could get more probable by adding a component to it. Instead
     * of silently dropping failure combinations, nothing is limited in that
     * case, which is the behaviour of before this method existed.
     */
    if (std::ranges::any_of(probabilities, [](double p) { return p > 1.0; }))
    {
        max_combination_size_by_probability =
            static_cast<unsigned int>(components.size());
        return;
    }

    // Limit 1: Take the too improbable components out of the combinatorics.
    // The relative order of the `components` is kept, so the order in which the
    // remaining failure combinations are generated does not change.
    std::vector<double> usable_probabilities;
    std::vector<std::string> usable_components;
    usable_probabilities.reserve(probabilities.size());
    usable_components.reserve(components.size());

    for (size_t i = 0; i < components.size(); i++)
    {
        if (probabilities[i] >= min_probability)
        {
            usable_probabilities.push_back(probabilities[i]);
            usable_components.push_back(components[i]);
        }
    }

    components.swap(usable_components);

    // Limit 2: Build the upper bound of every order out of the most probable
    // components. Only the probabilities are sorted here, not the components,
    // so the generated sequence stays untouched by this.
    std::ranges::sort(usable_probabilities, std::ranges::greater());

    max_combination_size_by_probability = 0;
    double upper_bound                  = 1.0;

    for (double probability : usable_probabilities)
    {
        upper_bound *= probability;

        // With this order and with every higher order, no failure combination
        // can reach `min_probability` anymore.
        if (upper_bound < min_probability) break;

        max_combination_size_by_probability++;
    }
}

std::vector<std::string> Machine::next_alt()
{
    // set new_fc
    bool new_fc = true;
    // unset accept_fc
    bool accept_fc = false;

    // init action state
    ActionState action_state = ActionState::BEGIN;

    // execute state machine
    while (action_state != ActionState::EXIT)
    {
        switch (action_state)
        {

        case ActionState::BEGIN:
            // is fc empty?
            if (failure_combination.empty())
            {
                // is begin flag set?
                if (begin)
                {
                    // unset begin flag
                    begin = false;
                    // push iterator of the smallest component onto the fc
                    failure_combination.push_back(
                        component_instance_map.begin());
                    // unset new_fc
                    new_fc = false;
                    // Retain state
                    // action_state = ActionState::BEGIN;
                }
                else // if (!begin)
                {
                    // set begin flag
                    begin = true;
                    // Swap state
                    action_state = ActionState::EXIT;
                }
            }
            else // if (!failure_combination.empty())
            {
                // Swap state
                action_state = ActionState::CORE_1;
            }
            break;

        case ActionState::CORE_1:
            // is accept_fc set?
            if (accept_fc)
            {
                // Swap state
                action_state = ActionState::EXIT;
            }
            else // if (!accept_fc)
            {
                // is last component ideal?
                if (read_rel_data(failure_combination.back()->first).is_ideal())
                {
                    // advance last component iterator
                    failure_combination.back()++;
                    // Swap state
                    action_state = ActionState::UPWARDS;
                }
                else // if(!read_rel_data(failure_combination.back()->first).is_ideal())
                {
                    // is fc too probable?
                    if (fc_is_too_probable())
                    {
                        // swap state
                        action_state = ActionState::CORE_2;
                    }
                    // is fc too improbable?
                    else if (fc_is_too_improbable())
                    {
                        // pop from fc
                        failure_combination.pop_back();
                        // advance last component iterator
                        failure_combination.back()++;
                    }
                    // is new_fc set
                    else if (new_fc)
                    {
                        // swap state
                        action_state = ActionState::CORE_2;
                    }
                    else
                    {
                        // set accept_fc
                        accept_fc = true;
                        // swap state
                        action_state = ActionState::UPWARDS;
                    }
                }
            }
            break;

        case ActionState::CORE_2:
            // unset new_fc
            new_fc = false;
            // duplicate last fc iterator by pushing new
            failure_combination.push_back(failure_combination.back());
            // advance last component iterator
            failure_combination.back()++;
            // swap state
            action_state = ActionState::UPWARDS;
            break;

        case ActionState::UPWARDS:
            // is last component iterator exhausted?
            if (failure_combination.back() == component_instance_map.end())
            {
                // pop from fc
                failure_combination.pop_back();
                // is fc empty?
                if (failure_combination.empty())
                {
                    // Swap state
                    action_state = ActionState::BEGIN;
                }
                else // if (!failure_combination.empty())
                {
                    // advance last component iterator
                    failure_combination.back()++;
                    // Retain state
                    // action_state = ActionState::UPWARDS;
                }
            }
            else // if (failure_combination.back() ==
                 // component_instance_map.end())
            {
                // Swap State
                action_state = ActionState::CORE_1;
            }
            break;

        case ActionState::EXIT:
            // This just exists and is never traversed due to the surrounding
            // while loop. The action from the diagram is happening after the
            // loop.
            break;
        }
    }

    // State Machine is done. Return the generated FC from the internal FC.
    return copy_failure_combination();
}

std::vector<std::string> Machine::copy_failure_combination()
{
    std::vector<std::string> copied_fc;

    copied_fc.reserve(failure_combination.size());
    for (auto &fc_it : failure_combination)
    {
        copied_fc.push_back(fc_it->first);
    }

    return copied_fc;
}

bool Machine::fc_is_too_improbable()
{
    /**
     * "Too improbable" means that the probability is too low. This is the
     * more likely use case.
     */

    if (use_probability)
    {
        return (accumulate_rel_data_in_fc().P() < min_probability);
    }
    else // if (!use_probability)
    {
        return ((failure_combination.size()) > max_combination_size);
    }
}

bool Machine::fc_is_too_probable()
{
    /**
     * "Too Probable" means that the probability is too high. This is the
     * less likely use case.
     */
    if (use_probability)
    {
        return (accumulate_rel_data_in_fc().P() > max_probability);
    }
    else // if (!use_probability)
    {
        return (failure_combination.size() < min_combination_size);
    }
}

Kochs::Object Machine::read_rel_data(const std::string &fc_component)
{
    return node_properties.at(component_instance_map.at(fc_component).front())
        .get_rel_data();
}

Kochs::Object Machine::accumulate_rel_data_in_fc()
{
    if (!failure_combination.empty())
    {
        /**
         * Seed the algorithm with the first component. If this is the only
         * component, that is also the end of the accumulation.
         */
        Kochs::Object curr_fc_zvkd =
            read_rel_data(failure_combination.front()->first);

        /**
         * If there are more than one component, they are handled in series
         * (this aligns with the MCS method).
         */
        for (size_t i = 1; i < failure_combination.size(); i++)
        {
            curr_fc_zvkd =
                curr_fc_zvkd & read_rel_data(failure_combination.at(i)->first);
        }

        /**
         * Done! Return the zvkd.
         */
        return curr_fc_zvkd;
    }
    else
    {
        /**
         * At empty fc, return an ideal component.
         */
        return Kochs::Object();
    }
}

void Machine::reset(MCSSettings mcs_settings)
{
    use_probability      = mcs_settings.use_probability;
    min_combination_size = mcs_settings.min_combination_size;
    max_combination_size = mcs_settings.max_combination_size;
    min_probability      = mcs_settings.min_probability;
    max_probability      = mcs_settings.max_probability;
    reset();
}

void Machine::reset()
{
    std::vector<std::string> components;
    std::ranges::copy(component_instance_map | std::views::keys,
                      std::back_inserter(components));

    if (use_probability) { limit_combinatorics_by_probability(components); }
    else
    {
        // Not used when limiting by combination size, but keep it in a defined
        // state.
        max_combination_size_by_probability =
            static_cast<unsigned int>(components.size());
    }

    cg = REBL::CombinationGenerator<std::string>(components);
    failure_combination =
        std::vector<std::map<std::string, std::vector<int>>::iterator>();
    begin = true;
    known_cuts.clear();
}

REBL::MCSSettings Machine::get_current_settings()
{
    return MCSSettings{.use_probability      = use_probability,
                       .min_combination_size = min_combination_size,
                       .max_combination_size = max_combination_size,
                       .min_probability      = min_probability,
                       .max_probability      = max_probability};
}