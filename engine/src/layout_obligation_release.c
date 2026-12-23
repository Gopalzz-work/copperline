#include "layout_obligation.h"
#include "layout_obligation_json.h"
#include "layout_profile.h"
#include "text.h"

/* The first obligation with a decision that has no proof. */
static uint32_t first_open(const CpOblSet *set)
{
    uint32_t first = 0U;
    for (size_t i = 0U; i < set->decision_count; ++i) {
        const CpOblDecision *decision = &set->decisions[i];
        if (decision->number > 0U && cp_obl_decision_open(set, decision)
            && (first == 0U || decision->number < first)) {
            first = decision->number;
        }
    }
    return first;
}

/* The first number without an obligation. */
static uint32_t first_gap(const CpOblSet *set)
{
    size_t index = 0U;
    while (index < set->count
           && (size_t)set->items[index].number == index + 1U) {
        index++;
    }
    return (uint32_t)(index + 1U);
}

/* The first active obligation after one number and before another, or 0. */
static uint32_t first_active(const CpOblSet *set,
                             // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
                             uint32_t after, uint32_t before)
{
    size_t index = after == 0U ? 0U : cp_obl_find(set, after) + 1U;
    for (; index < set->count && set->items[index].number < before; ++index) {
        if (cp_obl_active(set, &set->items[index])) {
            return set->items[index].number;
        }
    }
    return 0U;
}

void cp_obl_release_begin(CpOblRelease *release, CpOblSet *set,
                          const CpLayoutProfile *profile,
                          const CpOblAuthority *authority,
                          // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
                          uint64_t design_hash, uint64_t board_hash)
{
    cp_zero_bytes(release, sizeof *release);
    release->blocks[CP_OBL_BLOCK_DECISION_UNPROVEN] =
        cp_obl_verify(set, profile, authority);
    release->first[CP_OBL_BLOCK_DECISION_UNPROVEN] = first_open(set);
    release->blocks[CP_OBL_BLOCK_DECISION_MISSING] =
        authority != NULL && authority->has_all != NULL
            && authority->has_all(authority->context, set) ? 0U : 1U;
    release->change = set->change;
    release->board_hash = board_hash;
    release->profile_hash = profile == NULL ? 0U : profile->hash;
    release->derived = (bool)(design_hash != 0U
                              && set->derived == design_hash);
}

static void block(CpOblRelease *release, CpOblBlock reason, bool blocked)
{
    if (blocked) {
        release->first[reason] = release->blocks[reason] == 0U
            ? release->last : release->first[reason];
        release->blocks[reason]++;
    }
}

static bool accepted(const CpOblSet *set, const CpObligation *item)
{
    const CpOblDecision *decision =
        cp_obl_decision(set, item, CP_OBL_DECISION_ACCEPT);
    return (bool)(decision != NULL && decision->proven);
}

static void count_state(CpOblRelease *release, CpOblState state,
                        bool mandatory)
{
    switch (state) {
    case CP_OBL_PASS:
        release->passed++;
        break;
    case CP_OBL_FAIL:
        release->failed++;
        block(release, CP_OBL_BLOCK_FAILED, mandatory);
        break;
    case CP_OBL_NOT_APPLICABLE:
        release->not_applicable++;
        break;
    case CP_OBL_WAIVED:
        release->waived++;
        break;
    case CP_OBL_NOT_CHECKED:
    default:
        release->not_checked++;
        block(release, CP_OBL_BLOCK_NOT_CHECKED, mandatory);
        break;
    }
}

void cp_obl_release_add(CpOblRelease *release, const CpOblSet *set,
                        const CpOblResult *result)
{
    size_t index = cp_obl_find(set, result->number);
    if (index >= set->count || result->number <= release->last
        || result->board_hash != release->board_hash
        || result->profile_hash != release->profile_hash
        || result->change != set->change || set->change != release->change
        || !cp_obl_active(set, &set->items[index])) {
        return;
    }
    const CpObligation *item = &set->items[index];
    if (release->first[CP_OBL_BLOCK_RESULT_MISSING] == 0U) {
        release->first[CP_OBL_BLOCK_RESULT_MISSING] =
            first_active(set, release->last, result->number);
    }
    release->last = result->number;
    count_state(release, result->state, item->mandatory);
    if (item->dispute[0] != '\0') {
        release->disputed++;
    }
    block(release, CP_OBL_BLOCK_KICAD_PROOF_MISSING,
          (bool)(result->kicad_missing && item->mandatory));
    block(release, CP_OBL_BLOCK_OBLIGATION_UNCONFIRMED,
          (bool)(item->unconfirmed && !accepted(set, item)));
    block(release, CP_OBL_BLOCK_NOT_APPLICABLE,
          (bool)(result->state == CP_OBL_NOT_APPLICABLE && item->mandatory));
    block(release, CP_OBL_BLOCK_OBJECT_UNKNOWN,
          (bool)(item->mandatory && !cp_obl_objects_known(set, item)));
    /* The profile has its own reasons. */
    block(release, CP_OBL_BLOCK_LIMIT_NOT_ACCEPTED,
          (bool)(result->advisory && item->mandatory
                 && (cp_obl_choice_own(&result->choice)
                     || item->withdrawn || item->input_count > 0U)
                 && !accepted(set, item)));
}

static void check_profile(CpOblRelease *release, const CpOblSet *set,
                          const CpLayoutProfile *profile)
{
    if (profile == NULL) {
        release->blocks[CP_OBL_BLOCK_PROFILE_MISSING] = 1U;
        return;
    }
    release->blocks[CP_OBL_BLOCK_PROFILE_UNCONFIRMED] = profile->unconfirmed;
    if (cp_profile_adopted(profile, set)) {
        return;
    }
    bool other = (bool)(set->profile_id[0] != '\0'
        && (!cp_text_is(set->profile_id, profile->id)
            || !cp_text_is(set->profile_revision, profile->revision)));
    release->blocks[other ? CP_OBL_BLOCK_PROFILE_OTHER
                          : CP_OBL_BLOCK_PROFILE_NOT_ADOPTED] = 1U;
}

void cp_obl_release_end(CpOblRelease *release, const CpOblSet *set,
                        const CpLayoutProfile *profile)
{
    size_t active = 0U;
    for (size_t i = 0U; i < set->count; ++i) {
        active += cp_obl_active(set, &set->items[i]) ? 1U : 0U;
    }
    size_t checked = release->passed + release->failed;
    if (set->change != release->change) {
        release->first[CP_OBL_BLOCK_RESULT_MISSING] =
            first_active(set, 0U, UINT32_MAX);
    } else if (release->first[CP_OBL_BLOCK_RESULT_MISSING] == 0U) {
        release->first[CP_OBL_BLOCK_RESULT_MISSING] =
            first_active(set, release->last, UINT32_MAX);
    }
    /* After a change of the set, no result is for the current obligations. */
    size_t added = set->change != release->change ? 0U
        : checked + release->waived + release->not_checked
            + release->not_applicable;
    release->removed = set->count - active;
    release->blocks[CP_OBL_BLOCK_RESULT_MISSING] =
        active > added ? active - added : 0U;
    release->blocks[CP_OBL_BLOCK_NOTHING_CHECKED] = checked == 0U ? 1U : 0U;
    release->blocks[CP_OBL_BLOCK_OBLIGATION_MISSING] = set->missing;
    release->first[CP_OBL_BLOCK_OBLIGATION_MISSING] =
        set->missing == 0U ? 0U : first_gap(set);
    release->blocks[CP_OBL_BLOCK_NOT_DERIVED] =
        release->derived && set->change == release->change ? 0U : 1U;
    check_profile(release, set, profile);
    release->advisory = (bool)(release->blocks[CP_OBL_BLOCK_PROFILE_MISSING]
        + release->blocks[CP_OBL_BLOCK_PROFILE_OTHER]
        + release->blocks[CP_OBL_BLOCK_PROFILE_UNCONFIRMED]
        + release->blocks[CP_OBL_BLOCK_PROFILE_NOT_ADOPTED]
        + release->blocks[CP_OBL_BLOCK_OBJECT_UNKNOWN]
        + release->blocks[CP_OBL_BLOCK_LIMIT_NOT_ACCEPTED] > 0U);
    release->approvable = true;
    for (size_t i = 0U; i < (size_t)CP_OBL_BLOCK_COUNT; ++i) {
        if (release->blocks[i] > 0U) {
            release->approvable = false;
        }
    }
}
