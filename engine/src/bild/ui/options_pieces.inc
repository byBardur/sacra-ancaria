// The pieces of options_page.cpp in the picture "pezzi" of ancaria\pagine.anc: x, y, width, height, 4 pixels for a unit of the page.
// Written by menu\pezzi_opzioni.py.
enum class Piece { Empty, Right, Left, Check, Minus, Plus, Bar, Knob, PlateLeft, PlateMiddle, PlateRight, TitleLeft, TitleMiddle, TitleRight, Corner, Edge, Crown, Side, Glow, White, count };
constexpr float kPiecesWide = 1024.0f, kPiecesHigh = 512.0f, kPieceScale = 4.0f;
struct PieceAt { const char* name; float x, y, w, h; };
constexpr PieceAt kPieces[] = {
    {"Empty", 686, 10, 144, 144},
    {"Right", 850, 10, 144, 144},
    {"Left", 10, 182, 144, 144},
    {"Check", 174, 182, 144, 144},
    {"Minus", 338, 182, 144, 144},
    {"Plus", 502, 182, 144, 144},
    {"Bar", 666, 182, 136, 144},
    {"Knob", 822, 182, 132, 132},
    {"PlateLeft", 10, 10, 140, 152},
    {"PlateMiddle", 170, 10, 152, 152},
    {"PlateRight", 342, 10, 152, 152},
    {"TitleLeft", 226, 346, 42, 80},
    {"TitleMiddle", 288, 346, 232, 80},
    {"TitleRight", 540, 346, 42, 80},
    {"Corner", 514, 10, 152, 152},
    {"Edge", 754, 346, 132, 48},
    {"Crown", 602, 346, 132, 56},
    {"Side", 10, 346, 48, 132},
    {"Glow", 78, 346, 128, 128},
    {"White", 906, 346, 16, 16},
};
