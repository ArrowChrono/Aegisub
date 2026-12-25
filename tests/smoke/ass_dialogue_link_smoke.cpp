#include "../../src/ass_dialogue.h"

int main() {
	AssDialogue line;
	line.Text = R"({\b1}A{\b0}B)";
	return line.GetStrippedText() == "AB" && line.ParseTags().size() == 4 ? 0 : 1;
}
