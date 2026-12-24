/* Empty resource table. remoteproc looks for it in the ELF .resource_table section. */
#ifndef RESOURCE_TABLE_EMPTY_H
#define RESOURCE_TABLE_EMPTY_H
#include <stdint.h>
struct rc_resource_table {
	uint32_t ver;		/* table version, always 1 */
	uint32_t num;		/* number of resources: none */
	uint32_t reserved[2];
};
#ifdef __GNUC__
struct rc_resource_table rc_resource_table __attribute__((section(".resource_table"), used)) = { 1, 0, {0, 0} };
#else
#pragma DATA_SECTION(rc_resource_table, ".resource_table")
#pragma DATA_ALIGN(rc_resource_table, 16)
#pragma RETAIN(rc_resource_table)
const struct rc_resource_table rc_resource_table = { 1, 0, {0, 0} };
#endif
#endif
