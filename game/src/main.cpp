/*
This project uses the Raylib framework to provide us functionality for math, graphics, GUI, input etc.
See documentation here: https://www.raylib.com/, and examples here: https://www.raylib.com/examples.html
*/

// Note: in raylib, 2D coordinate system is x-right, y-down. Angles: positive goes clockwise, negative goes counter
#include "raylib.h"
#include "raymath.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"
#include <iostream>
#include <vector>

int screenWidth = 1600;
int screenHeight = 1400;

const unsigned int TARGET_FPS = 50;

Vector2 launchPosition = { 30, (float)(screenHeight - 50) }; // Slingshot position
float launchPositionAdjustmentSpeed = 50.0f;
float launchSpeed = 250.0f;
float launchAngle = -45.0f;  // Deg
float spawnDrag = 0.0f; // Damping value to apply to physics object velocities
// I will use spawn radius to create the expanding bird. for now its just assigned to each birds radius. 
float spawnRadius = 10.0f;

// Struct to contain position and velocity state (for exercise 2)
// to not have to copy pase the values in physics body, u can use inheritance. preferred method is using composition 

// Circle and half plane detection need to work differently
enum ColliderShape
{
    CIRCLE,
    HALFPLANE
};
// Shape part of a body. Abstract (pure virtual functions), so only Circle / HalfPlane can be created
class Collider
{
public:
    virtual ~Collider() = default; // so delete on a Collider* destroys the Circle/HalfPlane correctly
    virtual ColliderShape GetShape() = 0; // pure virtual function or "abstract" function to use polymorphism
    virtual void Draw(Vector2 position, Color color) = 0; 
};

class Circle : public Collider
{
public:
    float radius;

    Circle(float radius) : radius(radius) {}

    ColliderShape GetShape() override
    {
        return CIRCLE;
    }

    void Draw(Vector2 position, Color color) override
    {
        DrawCircleV(position, radius, color);
    }
};

class HalfPlane : public Collider
{
public:
    Vector2 normal; // unit vector pointing to the open side of the halfplane ({0, -1} = up, since y goes down in raylib)
    float length;
    float halfLength;
    float angle = 0.0f;

    HalfPlane(Vector2 normal, float length = 10000.0f) : normal(Vector2Normalize(normal)), length(length), halfLength(length * 0.5f) // normalize so it's always length 1
    {
        angle = atan2f(this->normal.x, -this->normal.y) * RAD2DEG;
    }
    ColliderShape GetShape() override
    {
        return HALFPLANE;
    }

    // getter for the direction perpendicular to the normal (direction of where the surface faces)
    Vector2 GetSurfaceDirection() const { return { -normal.y, normal.x }; } 

    float GetHalfLength() const { return halfLength; }

    void SetAngle(float degrees)
    {
        angle = degrees;
        normal = Vector2Rotate({ 0, -1 }, angle * DEG2RAD);
    }

    void Draw(Vector2 position, Color color) override
    {
        Vector2 normalDirection = GetSurfaceDirection();
        DrawLineEx(position - normalDirection * halfLength, position + normalDirection * halfLength, 3, color);
        DrawLineEx(position, position + normal * 60, 3, YELLOW); // normal arrow
        DrawCircleV(position + normal * 60, 5, YELLOW);
    }
/* 
    use later when needing to find the normal of a rotating plane
    Vector2 n = ((HalfPlane*)plane.collider)->normal;
    Vector2 GetNormal() { Vector2 dir = position2 - position; return Vector2Normalize({ dir.y, -dir.x }); }
 */
};

// Composition "has a": every body has a collider that decides its shape
class PhysicsBody
{
public:
    Collider* collider = nullptr;
    Vector2 position = Vector2 { 0, 0 };
    Vector2 velocity = Vector2 { 0, 0 };
    float mass = 1.0f;
    float drag = 0.0f;
    float gravityScale = 1.0f;
    float maxLifeTime = 10.0f;
    float currentLifeTime = 0.0f;
    float lifeTimeAfterHit = -1.0f; // maxLifeTime gets set to this when hit. -1 = hits don't affect lifetime
    float hitCooldown = 0.4f; // overlaps within this window count as the same hit
    Color color = RED;
    Color trailColor = BLACK;
    std::vector<Vector2> trail;
    static const int trail_Length = 150;

    bool isStatic = false;
    float bounce;
    float staticFriction; // resistance to start sliding
    float kineticFriction; // how slow it slides

    Vector2 normalForce = { 0, 0 };
    Vector2 frictionForce = { 0, 0 };
    bool dontDelete = false;


    float GetInverseMass() const { return isStatic ? 0.0f : 1.0f / mass; }

    PhysicsBody
    (
        Collider* collider,
        Vector2 position,
        Vector2 velocity = { 0, 0 },
        float drag = 0.0f,
        float gravityScale = 1.0f,
        bool isStatic = false,
        float maxLifeTime = 10.0f,
        float staticFriction = 0.25f,
        float kineticFriction = 0.15f,
        float bounce = 1.0f // 1.0 to not reduce a bounce by accident
    ):
        collider(collider),
        position(position),
        velocity(velocity),
        drag(drag),
        gravityScale(isStatic ? 0.0f : gravityScale),
        isStatic(isStatic),
        maxLifeTime(isStatic ? -1.0f : maxLifeTime),
        staticFriction(staticFriction),
        kineticFriction(kineticFriction),
        bounce(bounce)
    {}

    virtual ~PhysicsBody()
    {
        delete collider; // the body owns its collider
    }

    virtual void OnHit(PhysicsBody& other) {} // normal bodies ignore hits

    // FixedUpdate runs once per physics step (before the body moves) so velocity is the result of the previous steps collisions
    virtual void FixedUpdate() {}

protected:
    // shared by Bird and Pig: start or restart the countdown
    void StartHitCountdown()
    {
        maxLifeTime = lifeTimeAfterHit;
        currentLifeTime = 0.0f; // currentLifeTime doubles as "time since last hit"
    }

public:
    PhysicsBody(const PhysicsBody&) = delete;
    PhysicsBody& operator=(const PhysicsBody&) = delete;
};

class Bird : public PhysicsBody
{
public:
    bool hasLanded = false; // if the bird touched something at least once
    bool touchingGround = false; 
    bool countdownStarted = false;
    float restingSpeed = 15.0f;

    Bird(Collider* collider, Vector2 position, Vector2 velocity, float drag = 0.0f, float lifeTime = 10.0f, float lifeTimeAfterHit = 3.0f)
        : PhysicsBody(collider, position, velocity, drag, 1.0f, false, lifeTime) // default lifetime from spawn
    {
        this->lifeTimeAfterHit = lifeTimeAfterHit;
        bounce = 0.7f;
    }

    void OnHit(PhysicsBody& other) override
    {
        if (lifeTimeAfterHit < 0.0f) return;

        if (!hasLanded)
        {
            hasLanded = true;
            maxLifeTime = -1.0f;
        }
        if (other.isStatic) touchingGround = true;
    }

    void FixedUpdate() override
    {
        // start the deletion countdown once, when it's resting on the ground
        if (hasLanded && !countdownStarted && touchingGround && Vector2Length(velocity) < restingSpeed)
        {
            countdownStarted = true;
            StartHitCountdown();
        }
        touchingGround = false; // set it again next frame if still touching
    }
};

class Pig : public PhysicsBody
{
public:
    //float health = 100.0f;

    Pig(Collider* collider, Vector2 position, float lifeTimeAfterHit = 2.0f)
        : PhysicsBody(collider, position, { 0, 0 }, 0.0f, 1.0f, false, -1.0f)
    {
        this->lifeTimeAfterHit = lifeTimeAfterHit; 
        bounce = 0.7f;
    }

    void OnHit(PhysicsBody& other) override
    {
        //if (other.collider->GetShape() == HALFPLANE) return; // ground check
        if (other.isStatic) return; // ground check

        bool countdownRunning = maxLifeTime > 0.0f;
        if (countdownRunning && currentLifeTime < hitCooldown) return; // still the same impact

        StartHitCountdown(); // start countdown or restart on new hit
    }
};

struct Bounds2D
{
    Bounds2D(float top, float bottom, float left, float right)
    {
        min = { left, bottom};
        max = { right, top };
    }

    bool Contains (Vector2 point)
    {
        return point.x >= min.x && point.x <= max.x && point.y >= min.y && point.y <= max.y;
    }

private:
    Vector2 min;
    Vector2 max;
};
struct Contacts
{
    Vector2 normal = { 0, 0 };
    float howMuchOverlap = 0.0f;
};

//using const in this function stops the function from changing the a and b
bool isOverlappingCircle(const PhysicsBody& a, const PhysicsBody& b, Contacts& contacts)
{
    Vector2 displacement = b.position - a.position;
    float distanceSq = Vector2DotProduct(displacement, displacement);

    float radA = ((Circle*)a.collider)->radius; // cast to circle then get radius
    float radB = ((Circle*)b.collider)->radius;

    float sumRadius = radA + radB; // instead of square rooting, just multiply

    if (distanceSq >= sumRadius * sumRadius) return false;

    // if they overlap
    float distance = sqrtf(distanceSq);
    contacts.normal = (distance > 0.0001f) ? displacement * (1.0f / distance) : Vector2 { 0 , -1 };
    contacts.howMuchOverlap = sumRadius - distance;
    return true;
}

bool isOverlappingCircleHalfPlane(const PhysicsBody& circle, const PhysicsBody& plane, Contacts& contacts)
{
    HalfPlane* hp = (HalfPlane*)plane.collider;
    Vector2 normal = ((HalfPlane*)plane.collider)->normal;
    float radius = ((Circle*)circle.collider)->radius;

    Vector2 displacement = circle.position - plane.position; // d = C - P
    float height = Vector2DotProduct(displacement, hp->normal); // projecting d onto the normal = how far C is above the plane
    float alongDist = Vector2DotProduct(displacement, hp->GetSurfaceDirection()); // pos along the line

    if (height >= radius) return false; // above
    if (fabsf(alongDist) > hp->halfLength) return false; // past endpoint

    contacts.normal = Vector2Negate(hp->normal); // circle -> plane
    contacts.howMuchOverlap = radius - height;
    return true;
}

void ResolveCollision(PhysicsBody& a, PhysicsBody& b, const Contacts& contacts, float restingSpeed, float dt)
{
    float invA = a.GetInverseMass();
    float invB = b.GetInverseMass();
    float invMassSum = invA + invB;
    if (invMassSum == 0.0f) return; // if two static bodies, do nothing

    // ------------------------ BOUNCE LOGIC ----------------------- //

    // positional correction: push apart, split by mass. lighter objects move more, static dont move
    // allow a overlap so objects at rest stay in contact with the ground
    const float overlapAllowed = 0.5f;
    float depth = fmaxf(contacts.howMuchOverlap - overlapAllowed, 0.0f);
    Vector2 correction = contacts.normal * (depth / invMassSum);
    a.position -= correction * invA;
    b.position += correction * invB;

    // set impulse. change velocities to bounce
    Vector2 relVel = b.velocity - a.velocity;
    float velAlongNorm = Vector2DotProduct(relVel, contacts.normal);

    // if already moving apart. dont pull them back together
    if (velAlongNorm > 0.0f) return;

    // coefficient of restitution = e
    float e = fminf(a.bounce, b.bounce);

    if (-velAlongNorm < restingSpeed) e = 0.0f;

    float impulseMagnitude = -(1.0f + e) * velAlongNorm / invMassSum; // impulse magnitude

    Vector2 impulse = contacts.normal * impulseMagnitude;
    a.velocity -= impulse * invA;
    b.velocity += impulse * invB;

    // force = impulse / dt. a takes -impulse, b takes +impulse
    a.normalForce -= impulse * (1.0f / dt);
    b.normalForce += impulse * (1.0f / dt);

    // ---------------------------- Friction ---------------------- //

    // f = u x (mg x cosθ)
    relVel = b.velocity - a.velocity;
    Vector2 tangent = relVel - contacts.normal * Vector2DotProduct(relVel, contacts.normal);
    float tangentLength = Vector2Length(tangent);
    
    if (tangentLength < 0.0001f) return; // no slide
    tangent = Vector2Normalize(tangent);

    // set impulse needed to stop sliding
    float velAlongTan = Vector2DotProduct(relVel, tangent);
    float frictionMagnitude = -velAlongTan / invMassSum;

    // combine the two bodies coefficients
    float uStatic = sqrtf(a.staticFriction * b.staticFriction);
    float uKinetic = sqrtf(a.kineticFriction * b.kineticFriction);

    Vector2 frictionImpulse;
    if (fabsf(frictionMagnitude) <= impulseMagnitude * uStatic)
    {
        // static
        frictionImpulse = tangent * frictionMagnitude;
    }
    else
    {
        // kinetic: fix jitter when kf is higher than sf
        float kineticMagnitude = fminf(impulseMagnitude * uKinetic, fabsf(frictionMagnitude));
        frictionImpulse = tangent * (-kineticMagnitude);
    }

    a.velocity -= frictionImpulse * invA;
    b.velocity += frictionImpulse * invB;    

    a.frictionForce -= frictionImpulse * (1.0f / dt);
    b.frictionForce += frictionImpulse * (1.0f / dt);

}

void DrawVector(Vector2 start, Vector2 v, float scale, Color color)
{
    if (Vector2Length(v) < 0.001f) return;
    Vector2 end = start + v * scale;
    DrawLineEx(start, end, 3, color);
    DrawCircleV(end, 4, color);
}

// ---------------------------- Momentum ---------------------- //

Vector2 Momentum(const PhysicsBody& body) { return body.velocity * body.mass; } // p = m * v
float KineticEnergy(const PhysicsBody& body) { return 0.5f * body.mass * Vector2DotProduct(body.velocity, body.velocity); } // KE = 1/2 * m * |v|^2

// totals for a ball-vs-ball collision, before and after the impulse
struct CollisionRecord
{
    bool happened = false;
    Vector2 momentumBefore = { 0, 0 };
    Vector2 momentumAfter = { 0, 0 };
    float energyBefore = 0.0f;
    float energyAfter = 0.0f;
};

class PhysicsSimulation
{
    public:
        Vector2 gravity = { 0, 200 }; // Global acceleration due to gravity, in pixels/second/second
        const float FIXED_DELTA_TIME = 1.0f / (float)TARGET_FPS; // A fixed delta time variable is important to physics simulations
        Bounds2D bounds = Bounds2D((float)screenHeight, 0, 0, (float)screenWidth); // Bodies outside this area get removed
        CollisionRecord lastBallHit; // last ball-vs-ball collision, shown on screen to check momentum is conserved

        // to check if two vectors overlap, they must be parallel (cross product of their direction vectors equals 0) and the scalar projection of one segment has to fall within the range of the other
        // projection = dividing the dot product of the two vectors by the magnitude of the vector you are projecting to
        void CheckCollisions()
        {
            for (int i = 0; i < bodies.size(); i++)
            {
                bodies[i]->color = BLUE;
                bodies[i]->normalForce = { 0, 0 };
                bodies[i]->frictionForce = { 0, 0 };
            }
            // check collisions
            for (int i = 0; i < bodies.size(); i++)
            {
                for (int j = i + 1; j < bodies.size(); j++)
                {
                    PhysicsBody* bodyA = bodies[i];
                    PhysicsBody* bodyB = bodies[j];
                    Contacts contacts;

                    bool isOverlapping = false;

                    //Circle collision
                    // Circle A, Circle B
                    // dont use . because bodies is a ptr. bodyA->collider is the same as (*bodyA).collider
                    if (bodyA->collider->GetShape() == CIRCLE && bodyB->collider->GetShape() == CIRCLE)
                    {
                        isOverlapping = isOverlappingCircle(*bodyA, *bodyB, contacts);
                    }
                    else if (bodyA->collider->GetShape() == CIRCLE && bodyB->collider->GetShape() == HALFPLANE)
                    {
                        // circle-halfplane collision
                        isOverlapping = isOverlappingCircleHalfPlane(*bodyA, *bodyB, contacts);
                    }
                    else if (bodyA->collider->GetShape() == HALFPLANE && bodyB->collider->GetShape() == CIRCLE)
                    {
                        // REMOVE the = later
                        isOverlapping = isOverlappingCircleHalfPlane(*bodyB, *bodyA, contacts);
                        std::swap(bodyA, bodyB);
                    }
                    
                    if (isOverlapping)
                    {
                        // remember the totals before the impulse, to compare after
                        bool isBallPair = bodyA->collider->GetShape() == CIRCLE && bodyB->collider->GetShape() == CIRCLE;
                        Vector2 velocityABefore = bodyA->velocity;
                        Vector2 momentumBefore = Momentum(*bodyA) + Momentum(*bodyB);
                        float energyBefore = KineticEnergy(*bodyA) + KineticEnergy(*bodyB);

                        float restingSpeed = Vector2Length((gravity) * FIXED_DELTA_TIME * 2.0f);
                        ResolveCollision(*bodyA, *bodyB, contacts, restingSpeed, FIXED_DELTA_TIME);

                        // only record real hits, not two balls just resting against each other
                        if (isBallPair && Vector2Distance(velocityABefore, bodyA->velocity) > 1.0f)
                        {
                            lastBallHit.happened = true;
                            lastBallHit.momentumBefore = momentumBefore;
                            lastBallHit.momentumAfter = Momentum(*bodyA) + Momentum(*bodyB);
                            lastBallHit.energyBefore = energyBefore;
                            lastBallHit.energyAfter = KineticEnergy(*bodyA) + KineticEnergy(*bodyB);
                        }
                        bodyA->OnHit(*bodyB);
                        bodyB->OnHit(*bodyA);
                        bodyA->color = BLUE;
                        bodyB->color = LIGHTGRAY;
                    }
                    
                }
            }
        }

        void Update()
        {
            for (int i = 0; i < bodies.size(); i++)
            {
                bodies[i]->FixedUpdate();
                if (bodies[i]->isStatic) continue; // if static dont move
                
                //acceleration is change in velocity over time, gravity is our acceleration in pixels/sec/sec (px/sec)
                bodies[i]->velocity += gravity * bodies[i]->gravityScale * FIXED_DELTA_TIME;
                
                //apply drag to counteract velocity
                bodies[i]->velocity *= 1.0f - (bodies[i]->drag * FIXED_DELTA_TIME);
                
                //velocity is defined in pixels/second --> we need pixels/frame
                bodies[i]->position += bodies[i]->velocity * FIXED_DELTA_TIME;
                
                //create trail
                bodies[i]->trail.push_back(bodies[i]->position);
            }

            // loop backwards so erasing a bird doesn't skip the next one
            for (int i = bodies.size() - 1; i >= 0; i--)
            {
                if (bodies[i]->trail.size() > bodies[i]->trail_Length)
                {
                    bodies[i]->trail.erase(bodies[i]->trail.begin()); // Remove oldest point
                }

                // destroy with lifetime
                bodies[i]->currentLifeTime += FIXED_DELTA_TIME;
                bool isLifeTimeExpired = bodies[i]->maxLifeTime > 0.0f && bodies[i]->currentLifeTime >= bodies[i]->maxLifeTime;

                //destroy birds when off screen
                Vector2 p = bodies[i]->position;
                bool offScreenCheck = p.y > screenHeight + 100 || p.x > screenWidth + 100 || p.x < -100 || p.y < -100;
                if (!bodies[i]->dontDelete && (isLifeTimeExpired || offScreenCheck))
                {
                    delete bodies[i]; // free the body itself before removing its pointer
                    bodies.erase(bodies.begin() + i);
                }
            }
        }

        float forceDrawScale = 0.25f;
        float velocityDrawScale = 0.5f;

        void Draw()
        {
            for (int i = 0; i < bodies.size(); i++)
            {
                //draw trail first so the bird is drawn on top of it
                for (int t = 1; t < bodies[i]->trail.size(); t += 4)
                {
                    DrawCircleV(bodies[i]->trail[t], 2, bodies[i]->trailColor);
                }

                bodies[i]->collider->Draw(bodies[i]->position, bodies[i]->color); // virtual: each shape draws itself

                PhysicsBody* body = bodies[i];
                if (!body->isStatic)
                {
                    Vector2 gravityForce = gravity * body->gravityScale * body->mass;
                    DrawVector(body->position, gravityForce, forceDrawScale, PURPLE);
                    DrawVector(body->position, body->normalForce, forceDrawScale, GREEN);
                    DrawVector(body->position, body->frictionForce, forceDrawScale, ORANGE);
                    DrawVector(body->position, body->velocity, velocityDrawScale, RED);
                }
            }
        }

        // the simulation owns the body now and deletes it when it's removed
        void Add(PhysicsBody* body)
        {
            bodies.push_back(body);
        }

        void ClearOutOfBoundsBodies()
        {
            for (auto it = bodies.begin(); it != bodies.end(); )
            {
                if (!bounds.Contains((*it)->position))
                {
                    delete *it;
                    it = bodies.erase(it); // erase returns the next body, so don't advance
                }
                else
                {
                    it++;
                }
            }
        }

        // delete every body (used when a scenario restarts)
        void Clear()
        {
            for (int i = 0; i < bodies.size(); i++)
            {
                delete bodies[i];
            }
            bodies.clear();
        }

        ~PhysicsSimulation()
        {
            Clear();
        }

    private:
    // pointers, because PhysicsBody can't be copied (it owns its collider)
    std::vector<PhysicsBody*> bodies; // A container of all PhysicsBody in the simulation
};

// PhysicsBody bird; // = {Vector2{-1000, -1000,}, Vector2{ 0, 0 }};
PhysicsSimulation sim;
float margin = 0;
  // screenWidth = 1600 screenHeight = 1400

// ---------------------------- Scenarios ---------------------- //

enum Scenario
{
    SCENARIO_RAMP,      // last lab: friction on a tilting plane
    SCENARIO_BOUNCY,    // 1. a ball dropped onto the ground
    SCENARIO_POOL,      // 2. a moving ball hits a still ball
    SCENARIO_CANNON     // 3. two stacked balls dropped together (Galilean cannon)
};

// slider values for one sphere. used when the scenario (re)starts
struct SphereSettings
{
    float mass;
    float velX;
    float velY;
    float bounce;
};

bool SameSettings(const SphereSettings& a, const SphereSettings& b)
{
    return a.mass == b.mass && a.velX == b.velX && a.velY == b.velY && a.bounce == b.bounce;
}

int scenario = SCENARIO_BOUNCY;
SphereSettings sphereA, sphereB;     // what the sliders show
SphereSettings appliedA, appliedB;   // what the current run was started with

// handles to bodies the simulation owns. reset every time a scenario loads
PhysicsBody* ground = nullptr;
PhysicsBody* plane = nullptr;
PhysicsBody* ballA = nullptr;
PhysicsBody* ballB = nullptr;

// friction ramp settings (kept between restarts)
const int BIRD_COUNT = 4;
PhysicsBody* birds[BIRD_COUNT] = {};
float birdMasses[BIRD_COUNT] = { 1.0f, 2.0f, 5.0f, 10.0f };
float birdBounce = 0.6f;
float rampAngle = 0.0f;
float rampStaticFriction = 0.7f;
float rampKineticFriction = 0.3f;

const float groundTop = (float)screenHeight - 25; // y of the ground surface

// heavier balls are drawn bigger: radius grows with the cube root of mass (same density)
float RadiusForMass(float mass)
{
    return 15.0f + 10.0f * cbrtf(mass);
}

// creates a ball from the slider values, with its lowest point at bottomY
PhysicsBody* SpawnSphere(const SphereSettings& settings, float x, float bottomY)
{
    float radius = RadiusForMass(settings.mass);
    PhysicsBody* ball = new PhysicsBody(new Circle(radius), { x, bottomY - radius }, { settings.velX, settings.velY }, 0.0f, 1.0f, false, -1.0f);
    ball->mass = settings.mass;
    ball->bounce = settings.bounce;
    ball->dontDelete = true; // the screen info keeps a pointer to it
    sim.Add(ball);
    return ball;
}

// starting slider values for each scenario
void SetScenarioDefaults(int which)
{
    switch (which)
    {
    case SCENARIO_BOUNCY:
        sphereA = { 1.0f, 0.0f, 0.0f, 0.8f };
        sphereB = sphereA; // not used
        break;
    case SCENARIO_POOL:
        sphereA = { 1.0f, 400.0f, 0.0f, 1.0f }; // cue ball, rolling right
        sphereB = { 1.0f, 0.0f, 0.0f, 1.0f };   // still ball
        break;
    case SCENARIO_CANNON:
        sphereA = { 10.0f, 0.0f, 0.0f, 1.0f };  // big ball on the bottom
        sphereB = { 1.0f, 0.0f, 0.0f, 1.0f };   // small ball on top
        break;
    }
}

// deletes everything and builds the current scenario from the slider values
void LoadScenario()
{
    sim.Clear();
    sim.lastBallHit = CollisionRecord{};
    plane = ballA = ballB = nullptr;
    for (int i = 0; i < BIRD_COUNT; i++) birds[i] = nullptr;

    ground = new PhysicsBody(new HalfPlane({ 0, -1 }), { (float)screenWidth / 2, groundTop }, { 0, 0 }, 0.0f, 0.0f, true);
    ground->bounce = 1.0f;
    sim.Add(ground);

    switch (scenario)
    {
    case SCENARIO_RAMP:
        plane = new PhysicsBody(new HalfPlane({ 0, -1 }, 600.0f), { 600, (float)screenHeight - 250 }, { 0, 0 }, 0.0f, 0.0f, true, -1.0f, rampStaticFriction, rampKineticFriction, 1.0f);
        sim.Add(plane);

/*         PhysicsBody* plane2 = new PhysicsBody(new HalfPlane({ 1, -1 }, 250.f), {100, (float)screenHeight - 250}, { 0, 0 }, 0.0f, 0.0f, true);
        sim.Add(plane2);
        PhysicsBody* plane3 = new PhysicsBody(new HalfPlane({ -1, -1 }, 250.f), {1200, (float)screenHeight - 250}, { 0, 0 }, 0.0f, 0.0f, true);
        sim.Add(plane3); */

        for (int i = 0; i < BIRD_COUNT; i++)
        {
            birds[i] = new PhysicsBody(new Circle(20.0f), { 510.0f + i * 60.0f, (float)screenHeight - 700 }, { 0, 0 }, 0.0f, 1.0f, false, -1.0f);
            birds[i]->dontDelete = true;
            sim.Add(birds[i]);
        }
        break;

    case SCENARIO_BOUNCY:
        ballA = SpawnSphere(sphereA, screenWidth * 0.5f, groundTop - 700.0f); // dropped from 700 px up
        break;

    case SCENARIO_POOL:
        ballA = SpawnSphere(sphereA, 300.0f, groundTop); // both sitting on the table
        ballB = SpawnSphere(sphereB, 900.0f, groundTop);
        // smooth table: low friction so the balls glide like pool balls
        ballA->staticFriction = ballB->staticFriction = 0.05f;
        ballA->kineticFriction = ballB->kineticFriction = 0.03f;
        break;

    case SCENARIO_CANNON:
        // big ball 150 px above the ground, small ball sitting right on top of it (1 px gap)
        ballA = SpawnSphere(sphereA, screenWidth * 0.5f, groundTop - 150.0f);
        ballB = SpawnSphere(sphereB, screenWidth * 0.5f, ballA->position.y - RadiusForMass(sphereA.mass) - 1.0f);
        break;
    }

    appliedA = sphereA;
    appliedB = sphereB;
}

// one sphere's sliders: mass, starting velocity and bounce
void DrawSphereSliders(const char* title, SphereSettings& s, float y)
{
    GuiLabel(Rectangle{ 20, y, 440, 30 }, title);
    GuiSliderBar(Rectangle{ 200, y + 40, 150, 30 }, "Mass", TextFormat("%.1f", s.mass), &s.mass, 0.1f, 20.0f);
    GuiSliderBar(Rectangle{ 200, y + 80, 150, 30 }, "Velocity X", TextFormat("%.0f", s.velX), &s.velX, -600.0f, 600.0f);
    GuiSliderBar(Rectangle{ 200, y + 120, 150, 30 }, "Velocity Y", TextFormat("%.0f", s.velY), &s.velY, -600.0f, 600.0f);
    GuiSliderBar(Rectangle{ 200, y + 160, 150, 30 }, "Bounce", TextFormat("%.2f", s.bounce), &s.bounce, 0.0f, 1.0f);
}

float PotentialEnergy(const PhysicsBody& ball)
{
    float radius = ((Circle*)ball.collider)->radius;
    float height = groundTop - (ball.position.y + radius); // h = height of the ball's bottom above the ground
    return ball.mass * sim.gravity.y * height; // PE = m * g * h
}

// table of each ball's momentum and energy, plus the last ball-vs-ball collision
void DrawMomentumPanel()
{
    const int x = screenWidth - 770;
    const int fontSize = 20;
    int y = 60;

    DrawRectangle(x - 10, y - 10, 770, 270, Color{ 255, 255, 255, 40 });
    DrawText("Ball", x, y, fontSize, BLACK);
    DrawText("Mass", x + 70, y, fontSize, BLACK);
    DrawText("Velocity", x + 170, y, fontSize, BLACK);
    DrawText("Momentum p = m*v", x + 370, y, fontSize, BLACK);
    DrawText("KE", x + 640, y, fontSize, BLACK);

    PhysicsBody* balls[2] = { ballA, ballB };
    const char* names[2] = { "A", "B" };
    Vector2 totalMomentum = { 0, 0 };
    float totalKinetic = 0.0f;
    float totalPotential = 0.0f;

    for (int i = 0; i < 2; i++)
    {
        if (balls[i] == nullptr) continue;
        y += 30;
        Vector2 v = balls[i]->velocity;
        Vector2 p = Momentum(*balls[i]);
        float ke = KineticEnergy(*balls[i]);

        DrawText(names[i], x, y, fontSize, BLACK);
        DrawText(TextFormat("%.1f", balls[i]->mass), x + 70, y, fontSize, BLACK);
        DrawText(TextFormat("(%.0f, %.0f)", v.x, v.y), x + 170, y, fontSize, BLACK);
        DrawText(TextFormat("(%.0f, %.0f)", p.x, p.y), x + 370, y, fontSize, BLACK);
        DrawText(TextFormat("%.0f", ke), x + 640, y, fontSize, BLACK);

        totalMomentum += p;
        totalKinetic += ke;
        totalPotential += PotentialEnergy(*balls[i]);
    }

    y += 30;
    DrawText("Total", x, y, fontSize, BLACK);
    DrawText(TextFormat("(%.0f, %.0f)", totalMomentum.x, totalMomentum.y), x + 370, y, fontSize, BLACK);
    DrawText(TextFormat("%.0f", totalKinetic), x + 640, y, fontSize, BLACK);
    y += 30;
    DrawText(TextFormat("Total energy KE + PE = %.0f   (y is down: negative = up)", totalKinetic + totalPotential), x, y, fontSize, BLACK);

    if (ballB == nullptr) return; // one ball: no ball-vs-ball collisions

    y += 40;
    const CollisionRecord& hit = sim.lastBallHit;
    if (!hit.happened)
    {
        DrawText("Last A-B collision: none yet", x, y, fontSize, BLACK);
        return;
    }
    DrawText("Last A-B collision:", x, y, fontSize, BLACK);
    y += 30;
    DrawText(TextFormat("momentum  (%.0f, %.0f)  ->  (%.0f, %.0f)", hit.momentumBefore.x, hit.momentumBefore.y, hit.momentumAfter.x, hit.momentumAfter.y), x + 20, y, fontSize, BLACK);
    y += 30;
    DrawText(TextFormat("kinetic energy  %.0f  ->  %.0f", hit.energyBefore, hit.energyAfter), x + 20, y, fontSize, BLACK);
}

int main()
{
    sim.bounds = Bounds2D(screenHeight + margin, 0 - margin, 0 - margin, screenWidth + margin);
    InitWindow(screenWidth, screenHeight, "Physics-1");
    SetTargetFPS(TARGET_FPS);

    Color textColor = RED;
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
    GuiSetStyle(DEFAULT, TEXT_SPACING, 2);
    GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL, ColorToInt(textColor));
    GuiSetStyle(DEFAULT, TEXT_COLOR_FOCUSED, ColorToInt(textColor)); // when hovered
    GuiSetStyle(DEFAULT, TEXT_COLOR_PRESSED, ColorToInt(textColor)); // when dragging

    SetScenarioDefaults(scenario);
    LoadScenario();

    while (!WindowShouldClose())
    {
        BeginDrawing();
            ClearBackground(Color{ 100, 100, 166, 225});

            // GUI
            DrawText("Game Physics - Massan Kudsia-Meade 101620204", 1000, 20, 20, BLACK);

            // scenario picker: switching loads that scenario with its default slider values
            int previousScenario = scenario;
            GuiToggleGroup(Rectangle{ 10, 10, 190, 34 }, "Friction Ramp;Bouncy Ball;Pool Table;Galilean Cannon", &scenario);
            if (scenario != previousScenario)
            {
                SetScenarioDefaults(scenario);
                LoadScenario();
            }

            if (GuiButton(Rectangle{ 10, 54, 190, 34 }, "Restart (R)") || IsKeyPressed(KEY_R))
            {
                LoadScenario();
            }
            GuiSliderBar(Rectangle{ 330, 56, 150, 30 }, "Gravity", TextFormat("%.0f", sim.gravity.y), &sim.gravity.y, -1000, 1000);

            if (scenario == SCENARIO_RAMP)
            {
                DrawRectangle(0, 100, 470, 490, Color{255, 255, 255, 20 });
                GuiSliderBar(Rectangle{200, 110, 150, 30}, "LaunchSpeed", TextFormat("%.2f", launchSpeed), &launchSpeed, 1.0f, 500.0f);
                GuiSliderBar(Rectangle{200, 150, 150, 30}, "LaunchAngle", TextFormat("%.2f", launchAngle), &launchAngle, -89.7f, 89);
                GuiSliderBar(Rectangle{200, 190, 150, 30}, "Drag", TextFormat("%.2f", spawnDrag), &spawnDrag, 0, 10);
                GuiSliderBar(Rectangle{200, 230, 150, 30}, "Radius", TextFormat("%.2f", spawnRadius), &spawnRadius, 2, 50);
                GuiSliderBar(Rectangle{200, 270, 150, 30}, "Plane Angle", TextFormat("%.1f", rampAngle), &rampAngle, -90.0f, 90.0f);
                GuiSliderBar(Rectangle{200, 310, 150, 30}, "Kinetic Friction", TextFormat("%.2f", rampKineticFriction), &rampKineticFriction, 0.0f, 1.0f);
                GuiSliderBar(Rectangle{200, 350, 150, 30}, "Static Friction", TextFormat("%.2f", rampStaticFriction), &rampStaticFriction, 0.0f, 1.0f);
                GuiSliderBar(Rectangle{200, 390, 150, 30}, "Birds Bounce", TextFormat("%.2f", birdBounce), &birdBounce, 0.0f, 1.0f);
                for (int i = 0; i < BIRD_COUNT; i++)
                {
                    GuiSliderBar(Rectangle{200, 430.0f + i * 40, 150, 30}, TextFormat("Mass %d", i + 1), TextFormat("%.1f", birdMasses[i]), &birdMasses[i], 0.1f, 20.0f);
                }

                // apply the ramp sliders every frame
                ((HalfPlane*)plane->collider)->SetAngle(rampAngle);
                plane->kineticFriction = rampKineticFriction;
                plane->staticFriction = rampStaticFriction;
                for (int i = 0; i < BIRD_COUNT; i++)
                {
                    birds[i]->mass = birdMasses[i];
                    birds[i]->bounce = birdBounce;
                }

                if (IsKeyDown(KEY_UP))
                {
                    launchPosition.y -= launchPositionAdjustmentSpeed * GetFrameTime();
                }
                if (IsKeyDown(KEY_DOWN))
                {
                    launchPosition.y += launchPositionAdjustmentSpeed * GetFrameTime();
                }

                Vector2 velocityPreview = { cosf(launchAngle * DEG2RAD) * launchSpeed, sinf(launchAngle * DEG2RAD) * launchSpeed }; // use speed and angle
                DrawCircleV(launchPosition, 10, BROWN);
                DrawLineEx(launchPosition, launchPosition + velocityPreview, 2, GREEN);

                // spawn bird
                if (IsKeyPressed(KEY_SPACE))
                {
                    Bird* birdLaunch = new Bird(new Circle(spawnRadius), launchPosition, velocityPreview, spawnDrag, 10.0f, 8.0f);
                    sim.Add(birdLaunch);
                }
                if (IsKeyPressed(KEY_B))
                {
                    Bird* birdTest = new Bird(new Circle(spawnRadius), {600, 500}, {0,0}, spawnDrag, 8.0f, 1.0f);
                    sim.Add(birdTest);
                }
/*                 if (IsKeyPressed(KEY_N))
                {

                    Bird* birdTest2 = new Bird(new Circle(spawnRadius), {600, 500}, {0,0}, spawnDrag, 6.0f, 6.0f);
                    birdTest2->mass = 10;
                    sim.Add(birdTest2);
                } */
            }
            else
            {
                const char* titleA = "Ball A";
                const char* titleB = "Ball B";
                if (scenario == SCENARIO_POOL)   { titleA = "Ball A (cue ball)";    titleB = "Ball B (still ball)"; }
                if (scenario == SCENARIO_CANNON) { titleA = "Ball A (big, bottom)"; titleB = "Ball B (small, top)"; }

                bool twoBalls = scenario != SCENARIO_BOUNCY;
                DrawRectangle(0, 100, 470, twoBalls ? 430 : 210, Color{255, 255, 255, 20 });
                DrawSphereSliders(titleA, sphereA, 110);
                if (twoBalls) DrawSphereSliders(titleB, sphereB, 330);

                // changing a slider restarts the scenario so the new values are used right away
                if (!SameSettings(sphereA, appliedA) || !SameSettings(sphereB, appliedB))
                {
                    LoadScenario();
                }
            }

            sim.Update();
            sim.CheckCollisions();
            sim.Draw();

            if (scenario != SCENARIO_RAMP)
            {
                // label the balls so they match the sliders and the table
                if (ballA) DrawText("A", (int)ballA->position.x - 6, (int)ballA->position.y - 10, 20, WHITE);
                if (ballB) DrawText("B", (int)ballB->position.x - 6, (int)ballB->position.y - 10, 20, WHITE);
                DrawMomentumPanel();
            }

        EndDrawing();
    }

    CloseWindow();
    return 0;
}
