#include "violation_evidence.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    const uint64_t crossing = UINT64_C(1797163200000);
    assert(!evidence_visible(0, crossing));
    assert(!evidence_visible(crossing - 1, crossing));
    assert(!evidence_visible(crossing, 0));
    assert(evidence_visible(crossing, crossing));
    assert(evidence_visible(crossing + EVIDENCE_TTL_MS - 1, crossing));
    assert(!evidence_expired(crossing + EVIDENCE_TTL_MS - 1, crossing));
    assert(evidence_expired(crossing + EVIDENCE_TTL_MS, crossing));
    assert(!evidence_visible(crossing + EVIDENCE_TTL_MS, crossing));
    assert(!evidence_visible(crossing + 2 * EVIDENCE_TTL_MS, crossing));

    assert(evidence_frame_matches(500, 1000));
    assert(evidence_frame_matches(1500, 1000));
    assert(!evidence_frame_matches(499, 1000));
    assert(!evidence_frame_matches(1501, 1000));
    assert(EVIDENCE_MAX_BYTES == 24576);
    puts("Evidence expiry and frame window checks passed");
    return 0;
}
