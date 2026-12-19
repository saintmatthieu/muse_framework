/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-CLA-applies
 *
 * MuseScore
 * Music Composition & Notation
 *
 * Copyright (C) 2026 MuseScore Limited and others
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <gmock/gmock.h>

#include <map>

#include "audio/common/audiosanitizer.h"
#include "audio/common/rpc/rpcpacker.h"
#include "audio/main/internal/player.h"

#include "global/modularity/ioc.h"

#include "mocks/rpcchannelmock.h"

using ::testing::_;
using ::testing::Invoke;
using ::testing::NiceMock;

using namespace muse;
using namespace muse::audio;
using namespace muse::audio::rpc;

namespace muse::audio {
class Audio_PlayerTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        AudioSanitizer::setupMainThread();

        m_rpcChannel = std::make_shared<NiceMock<RpcChannelMock> >();
        modularity::globalIoc()->registerExport<IRpcChannel>("player_tests", m_rpcChannel);

        ON_CALL(*m_rpcChannel, send(_, _))
        .WillByDefault(Invoke([this](const Msg& msg, const ResponseHandler& onResponse) {
            m_requests[msg.code] = msg;
            m_responseHandlers[msg.callId] = onResponse;
        }));
    }

    void TearDown() override
    {
        modularity::globalIoc()->unregister<IRpcChannel>("player_tests");
    }

    std::shared_ptr<Player> makePlayer()
    {
        return std::make_shared<Player>(std::make_shared<modularity::Context>(1));
    }

    void respondToRequest(MsgCode code, const ByteArray& data)
    {
        const Msg& req = m_requests[code];
        m_responseHandlers[req.callId](make_response(req, data));
    }

    std::shared_ptr<NiceMock<RpcChannelMock> > m_rpcChannel;
    std::map<MsgCode, Msg> m_requests;
    std::map<CallId, ResponseHandler> m_responseHandlers;
};

TEST_F(Audio_PlayerTests, Init_RegistersReceiveStreamsOnResponse)
{
    auto player = makePlayer();

    EXPECT_CALL(*m_rpcChannel, addStream(_)).Times(2);

    player->init();

    respondToRequest(MsgCode::GetPlaybackStatus,
                     RpcPacker::pack(make_ok(), PlaybackStatus::Running, StreamId(101)));
    respondToRequest(MsgCode::GetPlaybackPosition,
                     RpcPacker::pack(make_ok(), secs_t(1.5), StreamId(102)));

    EXPECT_EQ(PlaybackStatus::Running, player->playbackStatus());
    EXPECT_EQ(secs_t(1.5), player->playbackPosition());
}

TEST_F(Audio_PlayerTests, Destruction_RemovesReceiveStreams)
{
    auto player = makePlayer();
    player->init();

    respondToRequest(MsgCode::GetPlaybackStatus,
                     RpcPacker::pack(make_ok(), PlaybackStatus::Running, StreamId(101)));
    respondToRequest(MsgCode::GetPlaybackPosition,
                     RpcPacker::pack(make_ok(), secs_t(1.5), StreamId(102)));

    EXPECT_CALL(*m_rpcChannel, removeStream(StreamId(101)));
    EXPECT_CALL(*m_rpcChannel, removeStream(StreamId(102)));

    player.reset();
}

TEST_F(Audio_PlayerTests, ResponseAfterDestruction_IsDropped)
{
    auto player = makePlayer();
    player->init();

    //! NOTE The engine's responses arrive only after the player is gone
    //! (e.g. the score was closed while the requests were in flight):
    //! they must be dropped, not delivered to the dead player
    EXPECT_CALL(*m_rpcChannel, addStream(_)).Times(0);
    EXPECT_CALL(*m_rpcChannel, removeStream(_)).Times(0);

    player.reset();

    respondToRequest(MsgCode::GetPlaybackStatus,
                     RpcPacker::pack(make_ok(), PlaybackStatus::Running, StreamId(101)));
    respondToRequest(MsgCode::GetPlaybackPosition,
                     RpcPacker::pack(make_ok(), secs_t(1.5), StreamId(102)));
}
}
