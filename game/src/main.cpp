/*
This project uses the Raylib framework to provide us functionality for math, graphics, GUI, input etc.
See documentation here: https://www.raylib.com/, and examples here: https://www.raylib.com/examples.html
*/

#include "raylib.h"
#include "raymath.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"
#include <vector>

int screenWidth = 1200;
int screenHeight = 800;

const unsigned int TARGET_FPS = 50;

enum ColliderShape
{
	CIRCLE,
	HALFPLANE
};

//Compositon = "Has a", Inheritance = "Is a"
//Class to contain position and velocity state (For Exercise 2)
class PhysicsBody
{
public:
	Vector2 position = Vector2{ 0,0 };
	Vector2 velocity = Vector2{ 0,0 };
	float mass = 1.0f;
	float gravityScale = 1.0f;
	float drag = 0.0f;
	Color color = YELLOW;
	
	// pure virtual functions have a declaration without definition
	virtual ColliderShape GetShape() = 0; // pure virtual function or "abstract" function to use polymorphism
	virtual void Draw() = 0; // inheriting classes must implement this function
};

class Circle : public PhysicsBody
{
public:
	float radius;

	ColliderShape GetShape() override
	{
		return CIRCLE;
	}

	void Draw() override
	{
		DrawCircleV(position, radius, color);
	}
};

class HalfPlane : public PhysicsBody
{
public:
	Vector2 GetNormal()
	{
		return normal;
	}

	void SetOrientation(float angleDegrees)
	{
		Vector2 baseNormal = { 0, -1 };
		normal = Vector2Rotate(baseNormal, angleDegrees * DEG2RAD);
	}

	ColliderShape GetShape() override
	{
		return HALFPLANE;
	}

	void Draw() override
	{
		Vector2 perpendicular = Vector2Rotate(normal, 90.0f * DEG2RAD);
		DrawLineEx(position - perpendicular * 10000, position + perpendicular * 10000, 2, color); // draw plane boundary
		DrawLineEx(position, position + normal * 50, 3, color);
	}
private:
	Vector2 normal = { 0,-1 }; // must be normalized or other math that assumes this will break
};

bool IsOverlappingCircleCircle(Circle* a, Circle* b)
{
	Vector2 disp = b->position - a->position;
	float dist = Vector2LengthSqr(disp);

	float radA = a->radius;
	float radB = b->radius;

	float sumRadius = radA + radB;
	return dist < sumRadius * sumRadius;
}

bool IsOverlappingCircleHalfPlane(Circle* circle, HalfPlane* halfplane)
{
	/*
	Define Plane as a point on the plane, and a normal vector defining its orientation
	Get relative displacement from any point on the plane to center of circle
	Dot product relative displacement with normal of plane
	If dot < radius then they overlap
	*/
	Vector2 displacement = circle->position - halfplane->position; // from arbitrary point on plane to circle center
	float dot = Vector2DotProduct(displacement, halfplane->GetNormal()); // project displacement onto normal
	return (dot <= circle->radius);
}

struct Bounds2D
{
	Bounds2D() : min{ 0,0 }, max{ 0,0 } {}

	Bounds2D(float top, float bottom, float left, float right)
	{
		min = { left, bottom };
		max = { right, top };
	}

	Vector2 min;
	Vector2 max;

	bool Contains(Vector2 point)
	{
		return point.x >= min.x && point.x <= max.x && point.y >= min.y && point.y <= max.y;
	}
};

//Class to contain global properties of Physics simulation, and to operate on them each frame
class PhysicsSimulation
{
public:
	Bounds2D bounds;
	Vector2 gravity = { 0, 200 }; // Global acceleration due to gravity, in pixels/second/second
	const float FIXED_DELTA_TIME = 1.0f / (float)TARGET_FPS; // A fixed delta time variable is important to physics simulations


	void CheckCollisions()
	{
		for (int i = 0; i < bodies.size(); i++)
		{
			//* before a pointer dereferences it, getting the actual object it refers to
			//x->a is short for (*x).a
			bodies[i]->color = GREEN;
		}

		//Check Collisions
		for (int i = 0; i < bodies.size(); i++)
		{
			for (int j = i + 1; j < bodies.size(); j++)
			{
				PhysicsBody* bodyA = bodies[i];
				PhysicsBody* bodyB = bodies[j];

				bool isOverlapping = false;

				if (bodyA->GetShape() == CIRCLE && bodyB->GetShape() == CIRCLE)
				{
					isOverlapping = IsOverlappingCircleCircle((Circle*)bodyA, (Circle*)bodyB);
				}
				else if (bodyA->GetShape() == CIRCLE && bodyB->GetShape() == HALFPLANE)
				{
					isOverlapping = IsOverlappingCircleHalfPlane((Circle*)bodyA, (HalfPlane*)bodyB);
				}
				else if (bodyA->GetShape() == HALFPLANE && bodyB->GetShape() == CIRCLE)
				{
					isOverlapping = IsOverlappingCircleHalfPlane((Circle*)bodyB, (HalfPlane*)bodyA);
				}

				if (isOverlapping)
				{
					bodyA->color = RED;
					bodyB->color = RED;
				}
			}
		}
	}

	void Update() // Declaration + Definition
	{
		//Update Positions with Kinematics
		for (int i = 0; i < bodies.size(); i++)
		{
			//PhysicsBody body = bodies[i];
			//velocity is defined in pixels/second --> we need pixels/frame
			bodies[i]->position += bodies[i]->velocity * FIXED_DELTA_TIME;
			//acceleration is change in velocity over time, gravity is our acceleration in pixels/sec/sec (px/sec^2)
			bodies[i]->velocity += gravity * bodies[i]->gravityScale * FIXED_DELTA_TIME;

			//Apply drag to counteract velocity!
			bodies[i]->velocity *= 1.0f - (bodies[i]->drag * FIXED_DELTA_TIME);
		}

		CheckCollisions();
	}

	void Draw()
	{
		for (int i = 0; i < bodies.size(); i++)
		{
			bodies[i]->Draw(); // use the polymorphic Draw function
		}
	}

	void Add(PhysicsBody* body)
	{
		bodies.push_back(body);
	}

	void ClearOutOfBoundsBodies()
	{
		for (auto it = bodies.begin(); it != bodies.end();)
		{
			//it is an "iterator" which points to an element in the array.
			//to access the element, dereference the iterator with *it
			//The element itself is a pointer, so to access position, we need to dereference that too
			//Hence (*it)->position, which is the same as (*(*it)).position
			if (!bounds.Contains((*it)->position))
			{
				//if we don't delete before erasing the pointer, we leak memory
				delete* it; //delete object the pointer points to 
				//(delete is used on pointers, we dereference iterator to get pointer to delete)
				it = bodies.erase(it);
			}

			if (it != bodies.end())
			{
				it++;
			}
		}
	}

private:
	std::vector<PhysicsBody*> bodies; // A container of all PhysicsBody in the simulation
};
float margin = 0;

//PhysicsBody bird;// = { Vector2{-1000,-1000}, Vector2{0,0} };
PhysicsSimulation sim;


Vector2 launchPosition; // Slingshot position
float launchPositionAdjustmentSpeed = 50.0f;
float launchSpeed = 100.0f; // Speed of the bird when launched
float launchAngle = 0.0f; // Angle to launch bird, from horizontal, in degrees
float spawnDrag = 0.01f; // Damping value to apply to physics object velocities
float spawnRadius = 10.0f;
float halfplaneOrientation = -5.0f;

int main()
{
	sim.bounds = Bounds2D(screenHeight + margin, (float)0 - margin, 0 - margin, screenWidth + margin);

	InitWindow(screenWidth, screenHeight, "Physics-1");
	SetTargetFPS(TARGET_FPS);

	Circle* target = new Circle(); // new keyword allocates memory for an object and returns pointer to it
	target->radius = 50;
	target->position = { 900, (float)screenHeight - 200 };
	target->gravityScale = 0.0f;
	sim.Add((PhysicsBody*) target); //& is reference operator. &variable gets the address of the variable to make a pointer
	//using "new" keyword also requires you to delete the object the pointer points to with "delete" or it will never be deallocated
	//allocated memory that is never deallocated is called a "memory leak" which causes your program to use more RAM for no benefit

	HalfPlane* ground = new HalfPlane();
	ground->position = { 800, (float)screenHeight - 20 };
	ground->SetOrientation(halfplaneOrientation);
	ground->gravityScale = 0.0f;
	sim.Add(ground);

	launchPosition = { 30, (float)(screenHeight - 50) };

	while (!WindowShouldClose())
	{
		BeginDrawing();
		ClearBackground(Color{ 100,100,166,255 });
		//GUI
		DrawRectangle(0, 0, 260, 600, Color{ 255,255,255,200 });
		GuiSlider(Rectangle{ 100,0,100,20 }, "LaunchSpeed", TextFormat("%.2f", launchSpeed), &launchSpeed, 1, 500);
		GuiSlider(Rectangle{ 100,30,100,20 }, "LaunchAngle", TextFormat("%.2f", launchAngle), &launchAngle, -89.67, 89);
		GuiSlider(Rectangle{ 100,60,100,20 }, "Gravity", TextFormat("%.2f", sim.gravity.y), &sim.gravity.y, -1000, 1000);
		GuiSlider(Rectangle{ 100,90,100,20 }, "Drag", TextFormat("%.2f", spawnDrag), &spawnDrag, 0, 10);
		GuiSlider(Rectangle{ 100,120,100,20 }, "Radius", TextFormat("%.2f", spawnRadius), &spawnRadius, 2, 50);
		GuiSlider(Rectangle{ 100,150,100,20 }, "Ground height", TextFormat("%.2f", ground->position.y), &ground->position.y, 0, screenHeight);
		GuiSlider(Rectangle{ 100,180,100,20 }, "Ground angle", TextFormat("%.2f", halfplaneOrientation), &halfplaneOrientation, -180, 180);
		ground->SetOrientation(halfplaneOrientation);
		if (IsKeyDown(KEY_UP))
		{
			launchPosition.y -= launchPositionAdjustmentSpeed * GetFrameTime();
		} if (IsKeyDown(KEY_DOWN))
		{
			launchPosition.y += launchPositionAdjustmentSpeed * GetFrameTime();
		}

		Vector2 velocityPreview = { cosf(launchAngle * DEG2RAD) * launchSpeed,  sinf(launchAngle * DEG2RAD) * launchSpeed }; // use speed and angle

		DrawCircleV(launchPosition, 5, BROWN);
		DrawLineEx(launchPosition, launchPosition + velocityPreview, 2, RED);

		//Spawn Bird (For Exercise 2)
		if (IsKeyPressed(KEY_SPACE))
		{
			Circle* birdToLaunch = new Circle();
			birdToLaunch->color = YELLOW;
			birdToLaunch->radius = spawnRadius;
			birdToLaunch->position = launchPosition;
			birdToLaunch->velocity = velocityPreview;
			birdToLaunch->drag = spawnDrag;

			sim.Add(birdToLaunch);
		}

		sim.ClearOutOfBoundsBodies();
		sim.Update();
		sim.Draw();

		EndDrawing();
	}

	CloseWindow();
	return 0;
}
