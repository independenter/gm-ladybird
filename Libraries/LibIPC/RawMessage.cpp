/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <LibIPC/RawMessage.h>

namespace IPC {

RawMessage::RawMessage(MessageHeader header, StringView message_name, ReceivedMessageBytes bytes, Vector<Attachment> attachments)
    : m_header(header)
    , m_message_name(message_name)
    , m_bytes(move(bytes))
    , m_attachments(move(attachments))
{
    set_request_id(header.request_id);
}

RawMessage::~RawMessage() = default;

ErrorOr<MessageBuffer> RawMessage::encode() const
{
    return Error::from_string_literal("A message that arrived undecoded cannot be encoded");
}

RawMessage::OutcomeInRust RawMessage::hand_to_rust(Function<void(FfiRawMessage)> const& hand_over)
{
    auto attachments = release_raw_attachments(move(m_attachments));
    struct Outcome : public OutcomeInRust {
        RawMessage& message;
    } outcome { {}, *this };
    // GCC rejects a ternary mixing nullptr with a lambda; resolve to a function pointer first.
    FfiThreadSafeMessagePoster (*make_reply_poster)(void*) = nullptr;
    if (reply_poster())
        make_reply_poster = [](void* outcome) { return static_cast<Outcome*>(outcome)->message.reply_poster()->to_ffi_with_one_reference(); };
    hand_over({
        .bytes_including_header = m_bytes.bytes(),
        .attachments = attachments,
        .outcome = &outcome,
        .respond = [](void* outcome, ReadonlyBytes bytes, ReadonlySpan<RawAttachment> attachments) { static_cast<Outcome*>(outcome)->response = make<MessageBuffer>(adopt_encoded_message(bytes, attachments)); },
        .did_misbehave = [](void* outcome, ReadonlyBytes what_the_peer_did) { static_cast<Outcome*>(outcome)->misbehavior = ByteString { what_the_peer_did }; },
        .make_reply_poster = make_reply_poster,
    });
    return { move(outcome.misbehavior), move(outcome.response) };
}

}
