// SPDX-License-Identifier: MPL-2.0
// Exercise the installed PC modules through Exec, without programming a device.
#include <proto/exec.h>
#include <proto/dos.h>
#include <interfaces/interrupt.h>
#include <stdio.h>
#include <string.h>

BOOL checkLegacyRoute(struct Interface* legacy, APTR key, const ULONG* cells, ULONG number);

static BOOL checkRoute(struct InterruptIFace* irq, struct Interface* legacy,
    const struct InterruptController* controller)
{
    // Pin zero, active low and level triggered in the PC I/O APIC binding.
    const ULONG cells[] = {0, 1};
    struct InterruptRoute route;

    if (irq->ResolveInterrupt(controller->ic_Key, cells, 2, &route) != INTERR_OK ||
        route.ir_Number != controller->ic_FirstNumber || route.ir_Flags != INTF_ACTIVE_LOW) {
        puts("Unexpected interrupt v2 route");
        return FALSE;
    }

    if (!checkLegacyRoute(legacy, controller->ic_Key, cells, route.ir_Number)) {
        puts("Legacy main v1 route disagrees with interrupt v2");
        return FALSE;
    }

    ULONG owner = 0, line = ~0UL;
    const struct TagItem tags[] = {
        {INTA_Controller, (ULONG)&owner},
        {INTA_Line, (ULONG)&line},
        {TAG_DONE, 0}
    };

    return irq->GetInterruptAttrsA(route.ir_Number, tags) == 2 &&
        owner == (ULONG)controller && line == 0;
}

static BOOL checkMessages(struct InterruptIFace* irq, const struct InterruptController* controller, ULONG flags)
{
    struct InterruptMessage messages[2];
    LONG status = irq->AllocInterruptMessages(controller->ic_Key, 2, flags, messages);

    if (status != INTERR_OK) {
        printf("Message allocation returned %ld\n", status);
        return FALSE;
    }

    BOOL valid = messages[0].im_Number != messages[1].im_Number;

    for (unsigned i = 0; i < 2; ++i) {
        if (messages[i].im_Number - controller->ic_FirstNumber >= controller->ic_Lines ||
            messages[i].im_Flags != INTF_EDGE) {
            valid = FALSE;
        }
    }

    if (flags & INTMF_BLOCK) {
        valid = valid && !(messages[0].im_Data & 1) &&
            messages[0].im_AddressHigh == messages[1].im_AddressHigh &&
            messages[0].im_AddressLow == messages[1].im_AddressLow &&
            messages[1].im_Data == messages[0].im_Data + 1;
    }

    status = irq->FreeInterruptMessages(messages, 2);
    return status == INTERR_OK && valid;
}

struct Delivery {
    volatile ULONG count, order;
    volatile BOOL wrongBase;
};

struct Listener {
    struct Delivery* delivery;
    ULONG id;
};

static ULONG record(struct ExceptionContext* context, struct ExecBase* sys, APTR data)
{
    // Exec software interrupts on Classic have no hardware exception frame.
    (void)context;
    struct Listener* listener = data;
    struct Delivery* delivery = listener->delivery;

    if ((APTR)sys != (APTR)SysBase) {
        delivery->wrongBase = TRUE;
    }

    delivery->order = delivery->order * 10 + listener->id;
    ++delivery->count;
    return 1;
}

static BOOL ring(struct InterruptIFace* irq, ULONG number, struct Delivery* delivery, ULONG expected)
{
    const struct TagItem set[] = {{INTA_Pending, TRUE}, {TAG_DONE, 0}};
    ULONG pending, active;
    const struct TagItem get[] = {
        {INTA_Pending, (ULONG)&pending}, {INTA_Active, (ULONG)&active}, {TAG_DONE, 0}
    };

    delivery->count = 0;
    delivery->order = 0;
    if (irq->DisableInterrupt(number) || irq->SetInterruptAttrsA(number, set) != 1 ||
        irq->GetInterruptAttrsA(number, get) != 2 || !pending || active || delivery->count) {
        return FALSE;
    }

    IExec->Disable();
    BOOL deferred = !irq->EnableInterrupt(number) && !delivery->count;
    IExec->Enable();
    IDOS->Delay(3);

    return deferred && irq->GetInterruptAttrsA(number, get) == 2 && !pending && !active &&
        !delivery->wrongBase && delivery->order == expected && delivery->count == (expected == 21 ? 2 : 1);
}

static BOOL checkDelivery(struct InterruptIFace* irq, APTR key)
{
    struct InterruptMessage message;
    if (irq->AllocInterruptMessages(key, 1, 0, &message)) {
        return FALSE;
    }

    ULONG number = message.im_Number;
    struct Delivery delivery = {0};
    struct Listener low = {&delivery, 1}, high = {&delivery, 2};
    struct Interrupt first = {
        .is_Node.ln_Type = NT_INTERRUPT, .is_Code = (APTR)record, .is_Data = &low
    };
    struct Interrupt second = {
        .is_Node.ln_Type = NT_INTERRUPT, .is_Node.ln_Pri = 5, .is_Code = (APTR)record, .is_Data = &high
    };
    BOOL passed = FALSE;

    if (!irq->AddInterruptServer(number, message.im_Flags, &first)) {
        if (ring(irq, number, &delivery, 1) && !irq->AddInterruptServer(number, message.im_Flags, &second)) {
            passed = ring(irq, number, &delivery, 21);
            if (irq->RemInterruptServer(number, &second) || !ring(irq, number, &delivery, 1)) {
                passed = FALSE;
            }
        }

        const struct TagItem clear[] = {{INTA_Pending, FALSE}, {TAG_DONE, 0}};
        irq->SetInterruptAttrsA(number, clear);
        if (irq->RemInterruptServer(number, &first)) {
            passed = FALSE;
        }
    }

    return !irq->FreeInterruptMessages(&message, 1) && passed;
}

static BOOL checkControllers(struct InterruptIFace* irq, struct Interface* legacy)
{
    struct InterruptController* controller = NULL;
    BOOL wired = FALSE, messages = FALSE;

    while ((controller = irq->NextInterruptController(controller))) {
        const char* name = controller->ic_Node.ln_Name;

        printf("%s starts at %lu with %lu lines\n", name, controller->ic_FirstNumber, controller->ic_Lines);

        if (!strcmp(name, "I/O APIC")) {
            if (!checkRoute(irq, legacy, controller)) {
                puts("I/O APIC route check failed");
                return FALSE;
            }
            wired = TRUE;
        } else if (!strcmp(name, "Local APIC")) {
            if (!checkMessages(irq, controller, INTMF_BLOCK) || !checkMessages(irq, controller, 0)) {
                puts("Local APIC message check failed");
                return FALSE;
            }
            if (!checkDelivery(irq, controller->ic_Key)) {
                puts("Software interrupt delivery failed");
                return FALSE;
            }
            puts("Software interrupt delivery passed");
            messages = TRUE;
        }
    }

    return wired && messages;
}

int main(void)
{
    struct Library* base = IExec->OpenLibrary(INTERRUPTNAME, INTERRUPT_VERSION);
    if (!base) {
        puts("Cannot open interrupt.library v2");
        return 20;
    }

    struct InterruptIFace* irq = (APTR)IExec->GetInterface(base, INTERRUPT_INTERFACE, INTERRUPT_VERSION, NULL);
    struct Interface* legacy = IExec->GetInterface(base, "main", 1, NULL);
    BOOL passed = irq && legacy && checkControllers(irq, legacy);

    if (legacy) {
        IExec->DropInterface(legacy);
    }
    if (irq) {
        IExec->DropInterface((struct Interface*)irq);
    }
    IExec->CloseLibrary(base);

    puts(passed ? "PC interrupt interfaces passed" : "PC interrupt interfaces failed");
    return passed ? 0 : 20;
}
