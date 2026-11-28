#include "game/world/generation/StructureFeatureIO.hpp"

#include "game/core/ByteArrayInputStream.hpp"
#include "game/core/DataInputStream.hpp"
#include "game/core/EndCityPieces.hpp"
#include "game/core/MineShaftPieces.hpp"
#include "game/core/MineShaftStart.hpp"
#include "game/core/NetherBridgePieces.hpp"
#include "game/core/OceanMonumentPieces.hpp"
#include "game/core/ShipwreckPiece.hpp"
#include "game/core/StrongholdPieces.hpp"
#include "game/data/ByteArrayTag.hpp"
#include "game/world/Level.hpp"
#include "game/world/generation/BuriedTreasureFeature.hpp"
#include "game/world/generation/EndCityFeature.hpp"
#include "game/world/generation/LargeFeature.hpp"
#include "game/world/generation/ModernVillagePieces.hpp"
#include "game/world/generation/VillageTemplatePieces.hpp"
#include "game/world/generation/NetherBridgeFeature.hpp"
#include "game/world/generation/OceanMonumentFeature.hpp"
#include "game/world/generation/OceanRuinFeature.hpp"
#include "game/world/generation/PillagerOutpostFeature.hpp"
#include "game/world/generation/RandomScatteredLargeFeature.hpp"
#include "game/world/generation/ScatteredFeaturePieces.hpp"
#include "game/world/generation/ShipwreckFeature.hpp"
#include "game/world/generation/StrongholdFeature.hpp"
#include "game/world/generation/StructureStart.hpp"
#include "game/world/generation/VillageFeature.hpp"
#include "game/world/generation/VillagePieces.hpp"
#include "game/world/generation/WoodlandMansionFeature.hpp"
#include "game/world/generation/WoodlandMansionPieces.hpp"
#include "platform/TLSStorage.hpp"

boost::unordered_map<std::wstring, StructureFeatureIO::StructureStartFactory> StructureFeatureIO::startFactories;
boost::unordered_map<unsigned int, std::wstring> StructureFeatureIO::startIds;
boost::unordered_map<std::wstring, StructureFeatureIO::StructurePieceFactory> StructureFeatureIO::pieceFactories;
boost::unordered_map<unsigned int, std::wstring> StructureFeatureIO::pieceIds;
static const unsigned int sStructureVersionTlsIndex = TlsAlloc();

void StructureFeatureIO::staticCtor()
{
    setStartId(eStructureStart_MineShaft, MineShaftStart::Create, LargeFeature::MINESHAFT);
    setStartId(eStructureStart_Village, VillageFeature::VillageStart::Create, LargeFeature::VILLAGE);
    setStartId(eStructureStart_NetherBridge, NetherBridgeFeature::NetherBridgeStart::Create, LargeFeature::FORTRESS);
    setStartId(eStructureStart_Stronghold, StrongholdFeature::StrongholdStart::Create, LargeFeature::STRONGHOLD);
    setStartId(eStructureStart_ScatteredFeature, RandomScatteredLargeFeature::ScatteredFeatureStart::Create,
               LargeFeature::TEMPLE);
    setStartId(eStructureStart_OceanMonument, OceanMonumentFeature::OceanMonumentStart::Create, LargeFeature::MONUMENT);
    setStartId(eStructureStart_EndCity, EndCityFeature::EndCityStart::Create, LargeFeature::END_CITY);
    setStartId(eStructureStart_WoodlandMansion, WoodlandMansionFeature::WoodlandMansionStart::Create,
               LargeFeature::MANSION);
    setStartId(eStructureStart_BuriedTreasure, BuriedTreasureFeature::BuriedTreasureStart::Create,
               LargeFeature::BURIED_TREASURE);
    setStartId(eStructureStart_Shipwreck, ShipwreckFeature::ShipwreckStart::Create, LargeFeature::SHIPWRECK);
    setStartId(eStructureStart_OceanRuin, OceanRuinFeature::OceanRuinStart::Create, LargeFeature::RUIN);

    MineShaftPieces::loadStatic();
    VillagePieces::loadStatic();
    ModernVillagePieces::registerPieces();
    VillageTemplatePieces::registerPieces();
    PillagerOutpostFeature::registerPieces();
    NetherBridgePieces::loadStatic();
    StrongholdPieces::loadStatic();
    ScatteredFeaturePieces::loadStatic();
    OceanMonumentPieces::loadStatic();
    EndCityPieces::loadStatic();
    WoodlandMansionPieces::loadStatic();
    setPieceId(eStructurePiece_ShipwreckPiece, ShipwreckPiece::Create, L"ShipwreckPiece");
    setPieceId(eStructurePiece_BuriedTreasurePiece, BuriedTreasureFeature::BuriedTreasurePiece::Create,
               L"BuriedTreasurePiece");
}

void StructureFeatureIO::setStartId(EStructureStart id, StructureStartFactory factory, const std::wstring& name)
{
    startFactories[name] = factory;
    startIds[id] = name;
}

void StructureFeatureIO::setPieceId(EStructurePiece id, StructurePieceFactory factory, const std::wstring& name)
{
    pieceFactories[name] = factory;
    pieceIds[id] = name;
}

int StructureFeatureIO::getVersion()
{
    const auto* version = static_cast<const int*>(TlsGetValue(sStructureVersionTlsIndex));
    return version ? *version : 0;
}

std::wstring StructureFeatureIO::getEncodeId(StructureStart* start)
{
    boost::unordered_map<unsigned int, std::wstring>::iterator entry = startIds.find(start->GetType());
    if (entry != startIds.end())
    {
        return entry->second;
    }

    return L"";
}

std::wstring StructureFeatureIO::getEncodeId(StructurePiece* piece)
{
    boost::unordered_map<unsigned int, std::wstring>::iterator entry = pieceIds.find(piece->GetType());
    if (entry != pieceIds.end())
    {
        return entry->second;
    }

    return L"";
}

StructureStart* StructureFeatureIO::loadStaticStart(ByteArrayTag* tag, Level* level)
{
    StructureStart* start = NULL;

    ByteArrayInputStream buffer(tag->getAsByteArray());
    DataInputStream input(&buffer);

    int version = input.readInt();
    void* previousVersion = TlsGetValue(sStructureVersionTlsIndex);
    TlsSetValue(sStructureVersionTlsIndex, &version);
    std::wstring id = input.readUTF();

    boost::unordered_map<std::wstring, StructureStartFactory>::iterator entry = startFactories.find(id);
    if (entry != startFactories.end())
    {
        start = (entry->second)();
        if (start != NULL)
        {
            bool discard = false;
            if (version == 0)
            {
                switch (start->GetType())
                {
                case eStructureStart_Village:
                case eStructureStart_ScatteredFeature:
                    discard = true;
                    break;
                default:
                    break;
                }
            }

            if (!discard)
            {
                start->load(level, &input);
                discard = start->getPieces()->empty();
            }
            if (discard)
            {
                delete start;
                start = NULL;
            }
        }
    }

    buffer.reset();
    TlsSetValue(sStructureVersionTlsIndex, previousVersion);
    return start;
}

StructurePiece* StructureFeatureIO::loadStaticPiece(DataInputStream* input, Level* level)
{
    StructurePiece* piece = NULL;

    std::wstring id = input->readUTF();

    boost::unordered_map<std::wstring, StructurePieceFactory>::iterator entry = pieceFactories.find(id);
    if (entry != pieceFactories.end())
    {
        piece = (entry->second)();
        if (piece != NULL)
        {
            piece->load(level, input);
        }
    }

    return piece;
}
