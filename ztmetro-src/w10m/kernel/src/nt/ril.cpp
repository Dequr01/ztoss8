#include "ril.hpp"

#include <algorithm>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

#include "../log.hpp"
#include "../phone.hpp"
#include "../vm.hpp"
#include "afd.hpp"

namespace pn {

namespace {

struct RilState {
    std::mutex mu;
    std::deque<std::vector<u8>> replies;
};

#pragma pack(push, 1)
struct RilReqHeader {
    u32 type;     // 3 = request
    u32 cmd_id;
    u64 context;
};

struct RilRespHeader {
    u32 type;        // 4 = response
    u32 result_code; // 1 = RIL_RESULT_OK, 2 = RIL_RESULT_ERROR
    u32 cmd_id;
    u64 context;
};
#pragma pack(pop)

void push_reply(RilState& st, u32 result_code, u32 cmd_id, u64 ctx, const void* payload = nullptr, size_t plen = 0) {
    std::vector<u8> msg(sizeof(RilRespHeader) + plen);
    RilRespHeader hdr{4, result_code, cmd_id, ctx};
    std::memcpy(msg.data(), &hdr, sizeof(hdr));
    if (payload && plen) std::memcpy(msg.data() + sizeof(hdr), payload, plen);
    std::lock_guard lk(st.mu);
    st.replies.push_back(std::move(msg));
}

}  // namespace

std::shared_ptr<File> ril_open(const std::u16string& device) {
    if (device != u"PNTRIL") return nullptr;
    auto f = std::make_shared<File>();
    f->dev = Device::Ril;
    f->state = std::make_shared<RilState>();
    PN_INFO("[ril] opened virtual RIL device");
    return f;
}

NTSTATUS ril_read(Call& c, const std::shared_ptr<File>& f, u64 buf, u32 len) {
    return submit_io(c, f, 0, [w = std::weak_ptr<File>(f), buf, len](NTSTATUS& s, u64& info, NTSTATUS end) {
        auto file = w.lock();
        if (end || !file) return s = end ? end : 0xC0000120, true;
        auto& st = *std::static_pointer_cast<RilState>(file->state);
        std::lock_guard lk(st.mu);
        if (st.replies.empty()) return false;
        const auto& m = st.replies.front();
        const u32 n = std::min<u32>(len, static_cast<u32>(m.size()));
        if (n) std::memcpy(gp<void>(buf), m.data(), n);
        info = n;
        s = len < m.size() ? st::BUFFER_OVERFLOW : st::SUCCESS;
        st.replies.pop_front();
        return true;
    });
}

NTSTATUS ril_write(Call& c, const std::shared_ptr<File>& f, u64 buf, u32 len) {
    if (len < sizeof(RilReqHeader)) return st::INVALID_PARAMETER;
    RilReqHeader req{};
    std::memcpy(&req, gp<void>(buf), sizeof(req));
    const u32 plen = len - static_cast<u32>(sizeof(RilReqHeader));
    u32 p0 = 0, p1 = 0, p2 = 0;
    if (plen >= 4) std::memcpy(&p0, gp<u8>(buf) + sizeof(RilReqHeader), 4);
    if (plen >= 8) std::memcpy(&p1, gp<u8>(buf) + sizeof(RilReqHeader) + 4, 4);
    if (plen >= 12) std::memcpy(&p2, gp<u8>(buf) + sizeof(RilReqHeader) + 8, 4);
    PN_INFO("[ril] req type=%u cmd=%u (0x%x) plen=%u p=[0x%x, 0x%x, 0x%x] ctx=0x%llx",
            req.type, req.cmd_id, req.cmd_id, plen, p0, p1, p2,
            static_cast<unsigned long long>(req.context));
    auto& st = *std::static_pointer_cast<RilState>(f->state);

    switch (req.cmd_id) {
        case 3:  // RIL_EnableNotifications
        case 4:  // RIL_DisableNotifications
        case 10: // RIL_SetNotificationFilterState
            push_reply(st, 1, req.cmd_id, req.context);
            break;
        case 5: {  // RIL_GetDriverVersion -> u32 (major << 16) | minor
            u32 ver = 0x00020000u;  // RIL v2.0
            push_reply(st, 1, req.cmd_id, req.context, &ver, sizeof(ver));
            break;
        }
        case 6: {  // RIL_GetDevCaps(dwCapsType = p0)
            if (p0 == 5) {  // RIL_CAPSTYPE_RADIOCONFIGURATION: u32 count + 16-byte entries
                u32 resp[5] = {
                    1u,           // count = 1
                    0u,           // config index / flags
                    1u,           // single-SIM (1 executor)
                    0x0000003Fu,  // executor 0 capabilities
                    0u            // executor 1 capabilities
                };
                push_reply(st, 1, req.cmd_id, req.context, resp, sizeof(resp));
            } else {
                u32 err[4] = {16, 0, 0x81000001u, 0};
                push_reply(st, 2, req.cmd_id, req.context, err, sizeof(err));
            }
            break;
        }
        case 7: {  // RIL_GetDeviceInfo(exec=p0, infoType=p1) -> NUL-terminated UTF-16 string (never log IMEI)
            std::u16string out;
            {
                win32k::UserGuard g;
                const char* im = phone().imei;
                if (im[0]) {
                    for (size_t i = 0; im[i] && i < 31; ++i) out.push_back(static_cast<char16_t>(im[i]));
                }
            }
            if (out.empty()) out = u"000000000000000";
            out.push_back(u'\0');
            push_reply(st, 1, req.cmd_id, req.context, out.data(), out.size() * sizeof(char16_t));
            break;
        }
        case 8: {  // RIL_GetEquipmentState -> u32 (3 = RIL_EQSTATE_FULL)
            u32 eq = 3u;
            push_reply(st, 1, req.cmd_id, req.context, &eq, sizeof(eq));
            break;
        }
        case 12: {  // RIL_EnumerateSlots -> { cbSize, dwParams=3, dwNumSlots=1, dwSlotState[0] }
            u32 slot_state = phone().sim_present.load(std::memory_order_relaxed) ? 3u /* ON_CARD_PRESENT */ : 1u /* OFF_EMPTY */;
            u32 slots[4] = {16u, 3u, 1u, slot_state};
            push_reply(st, 1, req.cmd_id, req.context, slots, sizeof(slots));
            break;
        }
        case 37: {  // RIL_GetRadioConfiguration -> u32 config index
            u32 idx = 0;
            push_reply(st, 1, req.cmd_id, req.context, &idx, sizeof(idx));
            break;
        }
        default: {
            u32 err[4] = {16, 0, 0x81000001u, 0};
            push_reply(st, 2, req.cmd_id, req.context, err, sizeof(err));
            break;
        }
    }
    retry_io();
    complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, len);
    return st::SUCCESS;
}

}  // namespace pn
