// profile: Caribbean Legend
// r[i] on a variable declared ref that holds an attribute reference: the attribute's i-th child
object session;
ref held;

int test_index_local_ref_to_attribute()
{
	DeleteAttribute(&session, "");
	session.animations.a = "sit";
	session.animations.b = "stand";
	ref animations = session.animations$ref(nullptr);
	aref second = animations[1];
	session.idle.key = animations[0];
	return GetAttributeName(second) == "b" && session.idle.key == "sit";
}

int test_index_global_ref_to_attribute()
{
	DeleteAttribute(&session, "");
	session.animations.a = "sit";
	session.animations.b = "stand";
	held = session.animations$ref(nullptr);
	aref first = held[0];
	return GetAttributeName(first) == "a";
}
