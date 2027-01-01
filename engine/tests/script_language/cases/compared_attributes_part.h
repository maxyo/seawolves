// a.x == b.x of two objects compares what the attributes hold, not whether they are one attribute: read by
// compared_attributes_cl.c and compared_attributes_legacy.c. Each function returns 0 at the first wrong answer.

object compared_a;
object compared_b;
object compared_row[3];

void FillCompared()
{
	compared_a.x = "town"; compared_a.y = "port"; compared_a.in.deep = "d"; compared_a.holder.x = "town";
	compared_b.x = "town"; compared_b.y = "sea"; compared_b.in.deep = "d";
	compared_row[0].x = "q"; compared_row[1].x = "q"; compared_row[2].x = "w";
}

string TextOf(ref holder) { return holder.x; }
bool SameX(ref left, ref right) { return left.x == right.x; }
bool OtherX(ref left, ref right) { return left.x != right.x; }
bool Given(bool value) { return value; }

int ComparedInConditions()
{
	FillCompared();
	if (compared_a.x != compared_b.x) return 0;
	if (compared_a.y == compared_b.y) return 0;
	if (!(compared_a.x == compared_b.x)) return 0;
	if ((compared_a.y) == (compared_b.y)) return 0;
	if (compared_a.x == compared_b.x && compared_a.y == compared_b.y) return 0;
	if (compared_a.x == compared_b.x && compared_a.y != compared_b.y) return 1;
	return 0;
}

int ComparedAsValues()
{
	FillCompared();
	bool same = compared_a.x == compared_b.x;
	bool other = compared_a.x != compared_b.x;
	bool both = (compared_a.x == compared_b.x) && (compared_a.y != compared_b.y);
	return same && !other && both && SameX(&compared_a, &compared_b) && !OtherX(&compared_a, &compared_b) &&
	       Given(compared_a.x == compared_b.x) && !Given(compared_a.y == compared_b.y);
}

int ComparedByPath()
{
	FillCompared();
	string name = "x";
	int first = 0;
	int second = 1;
	aref left;
	makearef(left, compared_a);
	aref right;
	makearef(right, compared_b);
	if (compared_a.in.deep != compared_b.in.deep) return 0;
	if (compared_row[first].x != compared_row[second].x) return 0;
	if (compared_row[first].x == compared_row[2].x) return 0;
	return compared_a.in.deep == compared_b.in.deep && compared_a.holder.x == compared_b.x &&
	       compared_row[first].x == compared_row[second].x && compared_row[first].x != compared_row[2].x &&
	       compared_a.(name) == compared_b.(name) && left.x == right.x && left.y != right.y;
}

int ComparedWithTexts()
{
	FillCompared();
	string text = "town";
	string copy = "town";
	ref named = &text;
	ref named_copy = &copy;
	if (named != named_copy) return 0;
	return TextOf(&compared_a) == TextOf(&compared_b) && TextOf(&compared_a) == compared_b.x &&
	       compared_a.x == TextOf(&compared_b) && compared_a.y != TextOf(&compared_b) && named == compared_a.x &&
	       compared_a.x == named && named == named_copy && named == "town";
}
