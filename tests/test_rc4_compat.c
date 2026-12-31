/* SPDX-License-Identifier: MIT
 * Linked with the codec of tag v1.0.0-rc4: what an old host or device does
 * with the new messages. */
#include <stdio.h>
#include <string.h>
#include "dfe_proto_v1.h"
#include "vectors_data.h"

static int failures;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static const vector *find(const char *name)
{
    for (size_t i = 0; i < sizeof(vectors) / sizeof(vectors[0]); i++) {
        if (strcmp(vectors[i].name, name) == 0) return &vectors[i];
    }
    printf("no vector %s\n", name);
    failures++;
    return &vectors[0];
}

int main(void)
{
    static const char *const jobs[] = { "preset_list_job_rename", "preset_list_job_delete" };
    static const char *const events[] = { "store_rename_saved", "store_delete_queued", "store_delete_failed" };
    dfe_preset_save_current save;
    dfe_preset_store_status status;
    dfe_preset_d136_tail tail;
    dfe_event event;
    const vector *v;

    /* Without SAVE_MODE the request is the rc4 one; with it an old device says BAD_ARG. */
    v = find("save_current");
    CHECK(dfe_preset_save_current_parse(v->payload, v->payload_len, &save));
    v = find("save_current_now");
    CHECK(!dfe_preset_save_current_parse(v->payload, v->payload_len, &save));

    v = find("store_snapshot_saved");
    CHECK(dfe_preset_store_status_parse(v->payload, v->payload_len, &status));
    /* Operations 3 and 4: the strict parser drops them, the common one accepts. */
    for (unsigned i = 0; i < 3u; i++) {
        v = find(events[i]);
        CHECK(!dfe_preset_store_status_parse(v->payload, v->payload_len, &status));
        CHECK(dfe_event_parse(v->payload, v->payload_len, &event));
    }
    /* The preset list stays readable, LAST_JOB included. */
    for (unsigned i = 0; i < 2u; i++) {
        v = find(jobs[i]);
        memset(&tail, 0, sizeof(tail));
        CHECK(dfe_preset_d136_tail_parse(v->payload, v->payload_len, &tail));
        CHECK(tail.last_job[0] == 3u + i);
    }
    printf("rc4 codec with new messages: %d failures\n", failures);
    return failures ? 1 : 0;
}
