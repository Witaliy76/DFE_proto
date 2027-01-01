/* SPDX-License-Identifier: MIT
 * Linked with the codec of tag v1.0.0-rc5: the spectrum bands of rc6 use the
 * old messages, so the old codec must read and build them. */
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
    uint8_t again[DFE_PROTO_MAX_PAYLOAD];
    dfe_scope_request request;
    dfe_scope scope;
    const vector *v;

    v = find("get_spectrum_bands");
    CHECK(dfe_scope_request_parse(v->payload, v->payload_len, &request));
    CHECK(request.kind == 2u && request.channel == 2u && request.points == 64u);
    CHECK(dfe_scope_request_build(&request, again, sizeof(again)) == v->payload_len);
    CHECK(memcmp(again, v->payload, v->payload_len) == 0);

    v = find("spectrum_bands");
    CHECK(v->payload_len == 146u && dfe_scope_parse(v->payload, v->payload_len, &scope));
    CHECK(scope.rate_hz == 48000u && scope.total_points == 64u && scope.point_count == 64u);
    CHECK(dfe_scope_point(&scope, 0) == -14000 && dfe_scope_point(&scope, 1) == -2350);
    CHECK(dfe_scope_point(&scope, 36) == 125 && dfe_scope_point(&scope, 63) == -14000);
    CHECK(dfe_scope_build(&scope, again, sizeof(again)) == v->payload_len);
    CHECK(memcmp(again, v->payload, v->payload_len) == 0);

    v = find("spectrum_bands_empty");
    CHECK(v->payload_len == DFE_SCOPE_HEADER_SIZE && dfe_scope_parse(v->payload, v->payload_len, &scope));
    CHECK(scope.capture_id == 1u && scope.rate_hz == 0u && scope.total_points == 0u);
    CHECK(scope.point_count == 0u && scope.data_len == 0u);
    CHECK(dfe_scope_build(&scope, again, sizeof(again)) == v->payload_len);
    CHECK(memcmp(again, v->payload, v->payload_len) == 0);

    printf("rc5 codec with spectrum bands: %d failures\n", failures);
    return failures ? 1 : 0;
}
