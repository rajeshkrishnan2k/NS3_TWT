/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

// Demonstrates Target Wake Time (TWT) operation in 802.11ax.
//
// Topology: 1 AP + N STAs in a single BSS, all 802.11ax.
//
// After all STAs associate, each STA initiates an individual, unannounced,
// non-trigger-based TWT agreement with the AP. The AP automatically
// Accepts. The STA's TwtPowerSaveManager schedules SP boundaries, sleeps
// the PHY between SPs, and gates UL channel access to within SPs. The
// AP's TwtScheduler buffers DL traffic and flushes it at SP start.
//
// Traffic: a UDP DL flow from the AP to each STA.
//
// At simulation end the program prints, per STA:
//   - DL throughput
//   - PHY sleep ratio (fraction of post-TWT-active time spent in SLEEP)
//   - number of TWT Service Periods observed
//
// Usage:
//   ./ns3 run "wifi-twt-individual --nStas=3 --wakeIntervalMs=50"
//
// Reference: IEEE 802.11-2020 9.4.2.199 (TWT element), 11.21 (TWT operation).

#include "ns3/application-container.h"
#include "ns3/ap-wifi-mac.h"
#include "ns3/boolean.h"
#include "ns3/command-line.h"
#include "ns3/config.h"
#include "ns3/internet-stack-helper.h"
#include "ns3/ipv4-address-helper.h"
#include "ns3/ipv4-global-routing-helper.h"
#include "ns3/log.h"
#include "ns3/mobility-helper.h"
#include "ns3/multi-model-spectrum-channel.h"
#include "ns3/node-container.h"
#include "ns3/spectrum-wifi-helper.h"
#include "ns3/sta-wifi-mac.h"
#include "ns3/string.h"
#include "ns3/twt-manager.h"
#include "ns3/twt-power-save-manager.h"
#include "ns3/twt-scheduler.h"
#include "ns3/udp-client-server-helper.h"
#include "ns3/uinteger.h"
#include "ns3/wifi-mac-helper.h"
#include "ns3/wifi-net-device.h"
#include "ns3/wifi-phy-state-helper.h"
#include "ns3/wifi-twt-configuration.h"

#include <iomanip>
#include <iostream>
#include <vector>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("WifiTwtIndividualExample");

namespace
{

/// Per-STA accounting collected during the run.
struct StaStats
{
    Time twtActiveAt{Time::Max()};       ///< when agreement transitioned to Active
    Time phySleepTotal{Time{0}};         ///< total time in SLEEP after agreement Active
    std::vector<Time> spStartTimes;      ///< absolute times of TwtSpStart events
};

/// Trace sink wired per STA.
void
OnPhyState(StaStats* s, Time start, Time duration, WifiPhyState state)
{
    if (state != WifiPhyState::SLEEP)
    {
        return;
    }
    if (s->twtActiveAt == Time::Max())
    {
        return;
    }
    const auto end = start + duration;
    const auto effectiveStart = std::max(start, s->twtActiveAt);
    if (effectiveStart >= end)
    {
        return;
    }
    s->phySleepTotal += (end - effectiveStart);
}

/// Trace sink for TwtSpStart.
void
OnSpStart(StaStats* s, Mac48Address /*peer*/, uint8_t /*flowId*/, uint8_t /*linkId*/)
{
    s->spStartTimes.push_back(Simulator::Now());
    if (s->twtActiveAt == Time::Max())
    {
        s->twtActiveAt = Simulator::Now();
    }
}

/// Diagnostic: per-SP per-STA TX MPDU counters.
struct DiagState
{
    std::vector<Mac48Address> staAddrs;
    std::vector<std::vector<uint32_t>> perSpPerSta; ///< per SP idx, per STA idx, count of MPDUs
    std::vector<Time> spBoundaries;                  ///< absolute time of each SP start
    Time spDur;
    bool enabled{false};
};

void
OnApPhyTxDiag(DiagState* d, WifiConstPsduMap psduMap, WifiTxVector, Watt_u)
{
    if (!d->enabled || d->spBoundaries.empty())
    {
        return;
    }
    const auto now = Simulator::Now();
    // Find the SP this transmission falls in.
    int spIdx = -1;
    for (int i = static_cast<int>(d->spBoundaries.size()) - 1; i >= 0; --i)
    {
        if (now >= d->spBoundaries[i] && now <= d->spBoundaries[i] + d->spDur + MilliSeconds(3))
        {
            spIdx = i;
            break;
        }
    }
    if (spIdx < 0)
    {
        return; // outside SP window — ignored for diagnostic
    }
    for (const auto& [staId, psdu] : psduMap)
    {
        const auto& hdr = psdu->GetHeader(0);
        if (!hdr.IsData())
        {
            continue;
        }
        for (size_t i = 0; i < d->staAddrs.size(); ++i)
        {
            if (d->staAddrs[i] == hdr.GetAddr1())
            {
                d->perSpPerSta[spIdx][i] += psdu->GetNMpdus();
                break;
            }
        }
    }
}

} // namespace

int
main(int argc, char* argv[])
{
    uint32_t nStas = 2;
    double simSeconds = 5.0;
    uint32_t wakeIntervalMs = 50;
    uint32_t wakeDurationMs = 5;
    double twtFirstSpSec = 1.0; // when the first SP starts (in TSF aka sim time)
    uint32_t udpRatePps = 200;
    uint32_t udpPktSize = 200;
    bool verbose = false;
    bool twt = true;
    bool diag = false;

    CommandLine cmd(__FILE__);
    cmd.AddValue("nStas", "Number of non-AP STAs", nStas);
    cmd.AddValue("simSeconds", "Total simulation time in seconds", simSeconds);
    cmd.AddValue("wakeIntervalMs", "TWT Wake Interval in milliseconds", wakeIntervalMs);
    cmd.AddValue("wakeDurationMs", "TWT Nominal Min Wake Duration in milliseconds", wakeDurationMs);
    cmd.AddValue("twtFirstSpSec", "Absolute time of the first SP (in seconds)", twtFirstSpSec);
    cmd.AddValue("udpRatePps", "UDP DL packet rate (packets/second)", udpRatePps);
    cmd.AddValue("udpPktSize", "UDP DL packet size (bytes)", udpPktSize);
    cmd.AddValue("verbose", "Enable TWT-related ns-3 logging", verbose);
    cmd.AddValue("twt", "Whether to enable TWT (set false for baseline)", twt);
    cmd.AddValue("diag", "Print per-SP per-STA AP TX MPDU counts", diag);
    cmd.Parse(argc, argv);

    if (verbose)
    {
        LogComponentEnable("TwtManager", LOG_LEVEL_INFO);
        LogComponentEnable("TwtPowerSaveManager", LOG_LEVEL_INFO);
        LogComponentEnable("TwtScheduler", LOG_LEVEL_INFO);
    }

    const Time simDuration = Seconds(simSeconds);
    const Time wakeInterval = MilliSeconds(wakeIntervalMs);
    const Time nominalWakeDuration = MilliSeconds(wakeDurationMs);
    const Time twtSetupTime = MilliSeconds(500); // start TWT negotiations
    const uint64_t firstTwtTsfUs = static_cast<uint64_t>(twtFirstSpSec * 1e6);

    NodeContainer apNode;
    apNode.Create(1);
    NodeContainer staNodes;
    staNodes.Create(nStas);

    SpectrumWifiPhyHelper phy;
    phy.SetChannel(CreateObject<MultiModelSpectrumChannel>());
    phy.Set("ChannelSettings", StringValue("{36, 20, BAND_5GHZ, 0}"));

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211ax);
    wifi.SetRemoteStationManager("ns3::IdealWifiManager");

    Ssid ssid("twt-example");

    WifiMacHelper staMac;
    staMac.SetType("ns3::StaWifiMac", "Ssid", SsidValue(ssid));
    if (twt)
    {
        staMac.SetPowerSaveManager("ns3::TwtPowerSaveManager");
    }
    NetDeviceContainer staDevs = wifi.Install(phy, staMac, staNodes);

    WifiMacHelper apMac;
    apMac.SetType("ns3::ApWifiMac", "Ssid", SsidValue(ssid));
    NetDeviceContainer apDev = wifi.Install(phy, apMac, apNode);

    // Enable TWT capabilities (the helper instantiated WifiTwtConfiguration
    // for ax+ devices, but defaults are off).
    if (twt)
    {
        DynamicCast<WifiNetDevice>(apDev.Get(0))
            ->GetTwtConfiguration()
            ->m_twtResponderSupport = true;
        for (uint32_t i = 0; i < nStas; ++i)
        {
            DynamicCast<WifiNetDevice>(staDevs.Get(i))
                ->GetTwtConfiguration()
                ->m_twtRequesterSupport = true;
        }
    }

    MobilityHelper mobility;
    auto pos = CreateObject<ListPositionAllocator>();
    pos->Add(Vector(0, 0, 0));
    for (uint32_t i = 0; i < nStas; ++i)
    {
        pos->Add(Vector(1.0 + i, 0, 0));
    }
    mobility.SetPositionAllocator(pos);
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    mobility.Install(apNode);
    mobility.Install(staNodes);

    InternetStackHelper internet;
    internet.Install(apNode);
    internet.Install(staNodes);

    Ipv4AddressHelper ipv4;
    ipv4.SetBase("10.0.0.0", "255.255.255.0");
    auto apIfs = ipv4.Assign(apDev);
    auto staIfs = ipv4.Assign(staDevs);
    Ipv4GlobalRoutingHelper::PopulateRoutingTables();

    // Per-STA traces and TWT request scheduling.
    std::vector<StaStats> stats(nStas);
    auto apMacPtr = DynamicCast<ApWifiMac>(
        DynamicCast<WifiNetDevice>(apDev.Get(0))->GetMac());

    DiagState diagState;
    if (diag)
    {
        diagState.enabled = true;
        diagState.spDur = nominalWakeDuration;
        diagState.staAddrs.resize(nStas);
        for (uint32_t i = 0; i < nStas; ++i)
        {
            auto m = DynamicCast<WifiNetDevice>(staDevs.Get(i))->GetMac();
            diagState.staAddrs[i] = m->GetAddress();
        }
        // Schedule SP boundary recording at firstTwtTsfUs + n*wakeInterval.
        const auto firstSp = MicroSeconds(firstTwtTsfUs);
        for (Time t = firstSp; t < simDuration; t += wakeInterval)
        {
            diagState.spBoundaries.push_back(t);
            diagState.perSpPerSta.emplace_back(nStas, 0u);
        }
        DynamicCast<WifiNetDevice>(apDev.Get(0))
            ->GetPhy(0)
            ->TraceConnectWithoutContext(
                "PhyTxPsduBegin",
                MakeBoundCallback(&OnApPhyTxDiag, &diagState));
    }

    for (uint32_t i = 0; i < nStas; ++i)
    {
        auto staDev = DynamicCast<WifiNetDevice>(staDevs.Get(i));
        auto staMacPtr = DynamicCast<StaWifiMac>(staDev->GetMac());
        auto staPhy = staDev->GetPhy(0);

        staPhy->GetState()->TraceConnectWithoutContext(
            "State",
            MakeBoundCallback(&OnPhyState, &stats[i]));

        if (!twt)
        {
            continue;
        }
        // Stagger by i*5ms so concurrent setups don't collide on the air.
        Simulator::Schedule(twtSetupTime + MilliSeconds(5 * i), [staMacPtr, apMacPtr, &stats, i,
                                                                  wakeInterval,
                                                                  nominalWakeDuration,
                                                                  firstTwtTsfUs]() {
            if (!staMacPtr->IsAssociated())
            {
                std::cerr << "STA " << i << " not associated, skipping TWT request\n";
                return;
            }
            auto twtMgr = staMacPtr->GetTwtManager();
            if (!twtMgr)
            {
                std::cerr << "STA " << i << " has no TwtManager (TWT not enabled?)\n";
                return;
            }
            if (auto twtPsm =
                    DynamicCast<TwtPowerSaveManager>(staMacPtr->GetPowerSaveManager()); twtPsm)
            {
                twtPsm->TraceConnectWithoutContext(
                    "TwtSpStart",
                    MakeBoundCallback(&OnSpStart, &stats[i]));
            }
            twtMgr->RequestIndividualTwt(apMacPtr->GetAddress(),
                                         /*flowId*/ static_cast<uint8_t>(i + 1),
                                         /*implicit*/ true,
                                         /*unannounced*/ true,
                                         /*triggerBased*/ false,
                                         wakeInterval,
                                         nominalWakeDuration,
                                         firstTwtTsfUs);
        });
    }

    // DL traffic: AP -> each STA via UDP, starting just after the first SP.
    ApplicationContainer servers;
    ApplicationContainer clients;
    const uint16_t basePort = 9000;
    for (uint32_t i = 0; i < nStas; ++i)
    {
        UdpServerHelper srv(basePort + i);
        servers.Add(srv.Install(staNodes.Get(i)));

        UdpClientHelper cli(staIfs.GetAddress(i), basePort + i);
        cli.SetAttribute("MaxPackets", UintegerValue(0xffffffff));
        cli.SetAttribute(
            "Interval",
            TimeValue(Seconds(1.0 / static_cast<double>(udpRatePps))));
        cli.SetAttribute("PacketSize", UintegerValue(udpPktSize));
        clients.Add(cli.Install(apNode));
    }
    servers.Start(Seconds(0));
    servers.Stop(simDuration);
    clients.Start(Seconds(twtFirstSpSec));
    clients.Stop(simDuration);

    Simulator::Stop(simDuration);
    Simulator::Run();

    // --- Summary ---
    std::cout << "\n===== TWT individual example: results =====\n";
    std::cout << std::fixed << std::setprecision(3);
    std::cout << "Standard:           802.11ax (HE)\n";
    std::cout << "STAs:               " << nStas << "\n";
    std::cout << "Wake interval:      " << wakeInterval.As(Time::MS) << "\n";
    std::cout << "Nominal wake dur.:  " << nominalWakeDuration.As(Time::MS) << "\n";
    std::cout << "First SP at:        " << Time(MicroSeconds(firstTwtTsfUs)).As(Time::S) << "\n";
    std::cout << "Sim duration:       " << simDuration.As(Time::S) << "\n";
    std::cout << "------------------------------------------\n";
    std::cout << " STA |  rxPkts  |  Mbps  | sleep%  | SPs\n";
    std::cout << "-----+----------+--------+---------+-----\n";
    for (uint32_t i = 0; i < nStas; ++i)
    {
        auto srv = DynamicCast<UdpServer>(servers.Get(i));
        const uint64_t rx = srv ? srv->GetReceived() : 0;
        const double mbps = (rx * udpPktSize * 8.0) / simDuration.GetSeconds() / 1e6;
        const Time observation = stats[i].twtActiveAt == Time::Max()
                                     ? Time{0}
                                     : (simDuration - stats[i].twtActiveAt);
        const double sleepFrac =
            observation.IsStrictlyPositive()
                ? static_cast<double>(stats[i].phySleepTotal.GetMicroSeconds()) /
                      observation.GetMicroSeconds()
                : 0.0;
        std::cout << std::setw(4) << i << " | " << std::setw(8) << rx << " | "
                  << std::setw(6) << std::fixed << std::setprecision(2) << mbps << " | "
                  << std::setw(6) << std::fixed << std::setprecision(1)
                  << (sleepFrac * 100.0) << "% | "
                  << std::setw(4) << stats[i].spStartTimes.size() << "\n";
    }
    std::cout << "==========================================\n";

    if (diag && diagState.enabled)
    {
        std::cout << "\n--- per-SP per-STA AP MPDU service (diag) ---\n";
        std::cout << "  SP |";
        for (uint32_t i = 0; i < nStas; ++i)
        {
            std::cout << " STA" << i << " |";
        }
        std::cout << "\n";
        for (size_t i = 0; i < diagState.spBoundaries.size(); ++i)
        {
            std::cout << std::setw(4) << i << " |";
            for (uint32_t s = 0; s < nStas; ++s)
            {
                std::cout << std::setw(5) << diagState.perSpPerSta[i][s] << " |";
            }
            std::cout << "\n";
        }
    }

    Simulator::Destroy();
    return 0;
}
