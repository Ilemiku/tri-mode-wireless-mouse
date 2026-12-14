#ifndef TRANSPORT_H
#define TRANSPORT_H

#include "reg32f1.h"

// 仅由 Transfer 调用，模式与 DPI 均取自入队时的快照。
u8 Transport_Send(u8 mode, const u8 *report, u8 dpi);

#endif
