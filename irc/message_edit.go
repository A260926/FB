// Copyright (c) 2026 Ergo Chat contributors
// released under the MIT license

package irc

import (
	"errors"
	"fmt"
	"strconv"
	"strings"
	"time"

	"github.com/ergochat/irc-go/ircmsg"

	"github.com/ergochat/ergo/irc/caps"
	"github.com/ergochat/ergo/irc/history"
	"github.com/ergochat/ergo/irc/modes"
	"github.com/ergochat/ergo/irc/utils"
)

// msgEditCommand is the vendor extension command implemented here.
const msgEditCommand = "MSGEDIT"

// msgEditFail sends the unified failure reply:
//
//	FAIL MSGEDIT <code> <#channel> <msgid> :<description>
func msgEditFail(rb *ResponseBuffer, server *Server, code, target, msgid, description string) {
	rb.Add(nil, server.name, "FAIL", msgEditCommand, code,
		utils.SafeErrorParam(target), utils.SafeErrorParam(msgid), description)
}

// msgeditHandler implements the ergo.chat/message-edit extension.
//
// Syntax (after negotiating ergo.chat/message-edit and message-tags):
//
//	MSGEDIT <#channel> <msgid> <expected-revision> :<new-text>
//
// The original message has revision 0; every successful edit increments it.
// On success the server relays one MSGEDIT event (carrying the new revision
// and text) to every session in the channel that negotiated the edit cap,
// including the originating session, regardless of echo-message.
func msgeditHandler(server *Server, client *Client, msg ircmsg.Message, rb *ResponseBuffer) bool {
	session := rb.session

	paramAt := func(i int) string {
		if i < len(msg.Params) {
			return msg.Params[i]
		}
		return ""
	}

	// The extension requires both the vendor capability and message-tags.
	if !session.capabilities.HasAll(caps.MessageEdit, caps.MessageTags) {
		msgEditFail(rb, server, "CAP_REQUIRED", paramAt(0), paramAt(1),
			client.t("You must negotiate the ergo.chat/message-edit and message-tags capabilities to edit messages"))
		return false
	}

	// The command is registered with minParams 0 so that every malformed
	// invocation is reported with the unified FAIL MSGEDIT shape.
	if len(msg.Params) < 4 {
		msgEditFail(rb, server, "INVALID_PARAMS", paramAt(0), paramAt(1),
			client.t("Usage: MSGEDIT <#channel> <msgid> <expected-revision> :<new-text>"))
		return false
	}

	target := msg.Params[0]
	targetMsgid := msg.Params[1]
	expectedStr := msg.Params[2]
	newText := msg.Params[3]

	// Only a plain "#channel" target is extended. Status-prefixed targets
	// ("@#chan", "+#chan", ...), "$#" mass targets and non-channel targets
	// (private messages, services) are not editable.
	if !strings.HasPrefix(target, "#") || target == "#" {
		msgEditFail(rb, server, "INVALID_PARAMS", target, targetMsgid,
			client.t("MSGEDIT requires a plain #channel target"))
		return false
	}
	if targetMsgid == "" {
		msgEditFail(rb, server, "INVALID_PARAMS", target, targetMsgid,
			client.t("MSGEDIT requires the message id of the message to edit"))
		return false
	}
	expectedRevision, err := strconv.Atoi(expectedStr)
	if err != nil || expectedRevision < 0 {
		msgEditFail(rb, server, "INVALID_PARAMS", target, targetMsgid,
			client.t("Expected revision must be a non-negative integer"))
		return false
	}
	if newText == "" {
		msgEditFail(rb, server, "INVALID_PARAMS", target, targetMsgid,
			client.t("New message text must not be empty"))
		return false
	}
	// The replacement body must not be a CTCP message (including ACTION).
	if strings.HasPrefix(newText, "\x01") {
		msgEditFail(rb, server, "INVALID_PARAMS", target, targetMsgid,
			client.t("CTCP messages cannot be edited"))
		return false
	}

	channel := server.channels.Get(target)
	if channel == nil {
		msgEditFail(rb, server, "UNKNOWN_MSGID", target, targetMsgid,
			client.t("This message does not exist or is too old"))
		return false
	}

	details := client.Details()

	// The new body must pass the same relay line-length check as an ordinary
	// single-line PRIVMSG from this client to this channel.
	config := server.Config()
	if !config.Server.Compatibility.allowTruncation {
		replacement := utils.SplitMessage{Message: newText}
		if !validateSplitMessageLen(history.Privmsg, details.nickMask, channel.Name(), replacement) {
			msgEditFail(rb, server, "INVALID_PARAMS", target, targetMsgid,
				client.t("New message text is too long to be relayed without truncation"))
			return false
		}
	}

	editedAt := time.Now().UTC().Round(0)

	// Serialize the commit and the event broadcast per channel. Together with
	// the matching lock in redactHandler this gives every receiver a single
	// consistent order of edits and redactions for the channel.
	channel.historyEventMu.Lock()
	defer channel.historyEventMu.Unlock()

	// The initiator must still be a member of the channel and currently able
	// to speak (moderation, muting, +R, ...).
	if !channel.hasClient(client) {
		msgEditFail(rb, server, "FORBIDDEN", target, targetMsgid,
			client.t("You are not on that channel"))
		return false
	}
	if canSpeak, mode := channel.CanSpeak(client); !canSpeak {
		msgEditFail(rb, server, "FORBIDDEN", target, targetMsgid,
			fmt.Sprintf(client.t("You cannot send to that channel (+%s)"), mode))
		return false
	}

	accountName := client.AccountName()
	if accountName == "*" {
		msgEditFail(rb, server, "FORBIDDEN", target, targetMsgid,
			client.t("You must be logged into an account to edit your messages"))
		return false
	}

	result, currentRevision, err := server.EditChannelMessage(channel, accountName,
		targetMsgid, expectedRevision, newText, editedAt)
	switch {
	case err == nil:
		// committed; broadcast the edit event below
	case errors.Is(err, history.ErrRevisionMismatch):
		msgEditFail(rb, server, "REVISION_MISMATCH", target, targetMsgid,
			fmt.Sprintf(client.t("Revision conflict: expected revision %d, but the current revision is %d"),
				expectedRevision, currentRevision))
		return false
	case errors.Is(err, history.ErrNotFound):
		msgEditFail(rb, server, "UNKNOWN_MSGID", target, targetMsgid,
			client.t("This message does not exist, has been redacted, expired, or evicted from history"))
		return false
	case errors.Is(err, history.ErrDisallowed):
		msgEditFail(rb, server, "FORBIDDEN", target, targetMsgid,
			client.t("You may only edit messages originally sent by your logged-in account"))
		return false
	case errors.Is(err, history.ErrUnsupportedStorage):
		msgEditFail(rb, server, "UNSUPPORTED_STORAGE", target, targetMsgid,
			client.t("Message editing is not supported by the configured history storage backend"))
		return false
	default:
		server.logger.Error("history", "MSGEDIT storage failure", err.Error())
		msgEditFail(rb, server, "STORAGE_ERROR", target, targetMsgid,
			client.t("Could not edit the message due to a storage error"))
		return false
	}

	// Exactly one MSGEDIT event per negotiated session in the channel. The
	// event's own msgid/time identify the notification; the original message
	// identity stays in the third parameter and in the stored record.
	eventMsgid := utils.GenerateSecretToken()
	isBot := client.HasMode(modes.Bot)
	eventTags := map[string]string{
		caps.RevisionTagName: strconv.Itoa(result.Revision),
		caps.EditedAtTagName: result.EditedAt.Format(time.RFC3339Nano),
	}
	chname := channel.Name()
	for _, member := range channel.Members() {
		for _, memberSession := range member.Sessions() {
			if !memberSession.capabilities.Has(caps.MessageEdit) {
				continue
			}
			tagsToSend := eventTags
			if !memberSession.capabilities.Has(caps.MessageTags) {
				// tags are only delivered to sessions that negotiated message-tags;
				// the new revision is still available as a command parameter.
				tagsToSend = nil
			}
			memberSession.sendFromClientInternal(false, result.EditedAt, eventMsgid,
				details.nickMask, details.accountName, isBot, tagsToSend,
				msgEditCommand, chname, targetMsgid,
				strconv.Itoa(result.Revision), newText)
		}
	}

	return false
}

// EditChannelMessage applies an atomic revision-CAS edit to a channel history
// record, dispatching to the in-memory ring buffer or the configured persistent
// history backend. The caller must hold the channel's historyEventMu.
func (server *Server) EditChannelMessage(channel *Channel, accountName, msgid string,
	expectedRevision int, newText string, editedAt time.Time) (result history.EditResult, currentRevision int, err error) {

	config := server.Config()
	status, _, _, _ := channel.historyStatus(config)
	switch status {
	case HistoryEphemeral:
		return channel.history.EditMessage(msgid, accountName, expectedRevision, newText, editedAt)
	case HistoryPersistent:
		editor, ok := server.historyDB.(history.Editor)
		if !ok {
			// MySQL and PostgreSQL backends do not implement in-place editing.
			err = history.ErrUnsupportedStorage
			return
		}
		return editor.EditMessage(msgid, accountName, expectedRevision, newText, editedAt)
	default: // HistoryDisabled
		err = history.ErrNotFound
		return
	}
}

// historyReplayTags augments the stored client tags of a replayed history item
// with the ergo.chat/revision and ergo.chat/edited-at tags for sessions that
// negotiated the message-edit capability. Items that were never edited (or
// legacy records without edit fields) carry neither tag. The returned map is
// always a fresh map when tags are added so the stored item is never mutated.
func historyReplayTags(session *Session, item *history.Item) map[string]string {
	if item.Revision == 0 || !session.capabilities.Has(caps.MessageEdit) {
		return item.Tags
	}
	tags := make(map[string]string, len(item.Tags)+2)
	for key, value := range item.Tags {
		tags[key] = value
	}
	tags[caps.RevisionTagName] = strconv.Itoa(item.Revision)
	tags[caps.EditedAtTagName] = item.EditedAt.UTC().Format(time.RFC3339Nano)
	return tags
}
