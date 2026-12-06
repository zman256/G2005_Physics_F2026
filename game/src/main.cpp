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
        angle = atan2f(this->normal.x, -this->normal.y) * RAD2DEG; // θ = atan2(n.x, -n.y), angle of n away from straight up
    }
    ColliderShape GetShape() override
    {
        return HALFPLANE;
    }

    // getter for the direction perpendicular to the normal (direction of where the surface faces)
    Vector2 GetSurfaceDirection() const { return { -normal.y, normal.x }; } // t = (-n.y, n.x), n rotated 90°

    float GetHalfLength() const { return halfLength; }

    void SetAngle(float degrees)
    {
        angle = degrees;
        normal = Vector2Rotate({ 0, -1 }, angle * DEG2RAD); // n = R(θ) * (0, -1), rotate "up" by θ
    }

    void Draw(Vector2 position, Color color) override
    {
        Vector2 normalDirection = GetSurfaceDirection();
        DrawLineEx(position - normalDirection * halfLength, position + normalDirection * halfLength, 3, color); // ends = P ± t * L/2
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


    float GetInverseMass() const { return isStatic ? 0.0f : 1.0f / mass; } // 1/m (static: 0, like infinite mass)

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
    Vector2 displacement = b.position - a.position; // d = B - A
    float distanceSq = Vector2DotProduct(displacement, displacement); // |d|² = d · d = dx² + dy²

    float radA = ((Circle*)a.collider)->radius; // cast to circle then get radius
    float radB = ((Circle*)b.collider)->radius;

    float sumRadius = radA + radB; // instead of square rooting, just multiply. rA + rB

    if (distanceSq >= sumRadius * sumRadius) return false; // no overlap if |d|² ≥ (rA + rB)²

    // if they overlap
    float distance = sqrtf(distanceSq); // |d| = √(d · d)
    contacts.normal = (distance > 0.0001f) ? displacement * (1.0f / distance) : Vector2 { 0 , -1 }; // n = d / |d|, unit vector from A to B
    contacts.howMuchOverlap = sumRadius - distance; // overlap = (rA + rB) - |d|
    return true;
}

bool isOverlappingCircleHalfPlane(const PhysicsBody& circle, const PhysicsBody& plane, Contacts& contacts)
{
    HalfPlane* hp = (HalfPlane*)plane.collider;
    Vector2 normal = ((HalfPlane*)plane.collider)->normal;
    float radius = ((Circle*)circle.collider)->radius;

    Vector2 displacement = circle.position - plane.position; // d = C - P
    float height = Vector2DotProduct(displacement, hp->normal); // projecting d onto the normal = how far C is above the plane. h = d · n
    float alongDist = Vector2DotProduct(displacement, hp->GetSurfaceDirection()); // pos along the line. s = d · t

    if (height >= radius) return false; // above. no contact if h ≥ r
    if (fabsf(alongDist) > hp->halfLength) return false; // past endpoint. |s| > L/2

    contacts.normal = Vector2Negate(hp->normal); // circle -> plane. n_contact = -n
    contacts.howMuchOverlap = radius - height; // overlap = r - h
    return true;
}

void ResolveCollision(PhysicsBody& a, PhysicsBody& b, const Contacts& contacts, float restingSpeed, float dt)
{
    float invA = a.GetInverseMass(); // 1/mA
    float invB = b.GetInverseMass(); // 1/mB
    float invMassSum = invA + invB; // 1/mA + 1/mB
    if (invMassSum == 0.0f) return; // if two static bodies, do nothing

    // ------------------------ BOUNCE LOGIC ----------------------- //

    // positional correction: push apart, split by mass. lighter objects move more, static dont move
    // allow a overlap so objects at rest stay in contact with the ground
    const float overlapAllowed = 0.5f;
    float depth = fmaxf(contacts.howMuchOverlap - overlapAllowed, 0.0f); // depth = max(overlap - allowed, 0)
    Vector2 correction = contacts.normal * (depth / invMassSum); // c = n * depth / (1/mA + 1/mB)
    a.position -= correction * invA; // A = A - c * (1/mA)
    b.position += correction * invB; // B = B + c * (1/mB)

    // set impulse. change velocities to bounce
    Vector2 relVel = b.velocity - a.velocity; // v_rel = vB - vA
    float velAlongNorm = Vector2DotProduct(relVel, contacts.normal); // v_n = v_rel · n (negative = moving toward each other)

    // if already moving apart. dont pull them back together
    if (velAlongNorm > 0.0f) return; // v_n > 0

    // coefficient of restitution = e
    float e = fminf(a.bounce, b.bounce); // e = min(eA, eB)

    if (-velAlongNorm < restingSpeed) e = 0.0f; // if |v_n| < v_rest then e = 0

    float impulseMagnitude = -(1.0f + e) * velAlongNorm / invMassSum; // impulse magnitude. j = -(1 + e) * v_n / (1/mA + 1/mB)

    Vector2 impulse = contacts.normal * impulseMagnitude; // J = j * n
    a.velocity -= impulse * invA; // vA = vA - J / mA
    b.velocity += impulse * invB; // vB = vB + J / mB

    // force = impulse / dt. a takes -impulse, b takes +impulse
    a.normalForce -= impulse * (1.0f / dt); // N = J / Δt
    b.normalForce += impulse * (1.0f / dt);

    // ---------------------------- Friction ---------------------- //

    // f = μ * N   (on a slope at rest: N = m * g * cosθ)
    relVel = b.velocity - a.velocity; // v_rel = vB - vA (after the bounce)
    Vector2 tangent = relVel - contacts.normal * Vector2DotProduct(relVel, contacts.normal); // t = v_rel - (v_rel · n) * n, the part along the surface
    float tangentLength = Vector2Length(tangent); // |t|

    if (tangentLength < 0.0001f) return; // no slide
    tangent = Vector2Normalize(tangent); // t̂ = t / |t|

    // set impulse needed to stop sliding
    float velAlongTan = Vector2DotProduct(relVel, tangent); // v_t = v_rel · t̂
    float frictionMagnitude = -velAlongTan / invMassSum; // j_t = -v_t / (1/mA + 1/mB)

    // combine the two bodies coefficients
    float uStatic = sqrtf(a.staticFriction * b.staticFriction); // μs = √(μsA * μsB)
    float uKinetic = sqrtf(a.kineticFriction * b.kineticFriction); // μk = √(μkA * μkB)

    Vector2 frictionImpulse;
    if (fabsf(frictionMagnitude) <= impulseMagnitude * uStatic) // static if |j_t| ≤ μs * j
    {
        // static
        frictionImpulse = tangent * frictionMagnitude; // Jf = j_t * t̂ (stops sliding completely)
    }
    else
    {
        // kinetic: fix jitter when kf is higher than sf
        float kineticMagnitude = fminf(impulseMagnitude * uKinetic, fabsf(frictionMagnitude)); // min(μk * j, |j_t|)
        frictionImpulse = tangent * (-kineticMagnitude); // Jf = -μk * j * t̂ (against the slide)
    }

    a.velocity -= frictionImpulse * invA; // vA = vA - Jf / mA
    b.velocity += frictionImpulse * invB; // vB = vB + Jf / mB

    a.frictionForce -= frictionImpulse * (1.0f / dt); // f = Jf / Δt
    b.frictionForce += frictionImpulse * (1.0f / dt);

}

void DrawVector(Vector2 start, Vector2 v, float scale, Color color)
{
    if (Vector2Length(v) < 0.001f) return;
    Vector2 end = start + v * scale; // end = start + v * scale
    DrawLineEx(start, end, 3, color);
    DrawCircleV(end, 4, color);
}

class PhysicsSimulation
{
    public:
        Vector2 gravity = { 0, 200 }; // Global acceleration due to gravity, in pixels/second/second
        const float FIXED_DELTA_TIME = 1.0f / (float)TARGET_FPS; // A fixed delta time variable is important to physics simulations. Δt = 1 / 50 = 0.02 s
        Bounds2D bounds = Bounds2D((float)screenHeight, 0, 0, (float)screenWidth); // Bodies outside this area get removed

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
                        float restingSpeed = Vector2Length((gravity) * FIXED_DELTA_TIME * 2.0f); // v_rest = |g| * Δt * 2
                        ResolveCollision(*bodyA, *bodyB, contacts, restingSpeed, FIXED_DELTA_TIME);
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
                bodies[i]->velocity += gravity * bodies[i]->gravityScale * FIXED_DELTA_TIME; // v = v + g * Δt

                //apply drag to counteract velocity
                bodies[i]->velocity *= 1.0f - (bodies[i]->drag * FIXED_DELTA_TIME); // v = v * (1 - k * Δt)

                //velocity is defined in pixels/second --> we need pixels/frame
                bodies[i]->position += bodies[i]->velocity * FIXED_DELTA_TIME; // x = x + v * Δt (using the new v: semi-implicit Euler)
                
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
                bodies[i]->currentLifeTime += FIXED_DELTA_TIME; // t = t + Δt
                bool isLifeTimeExpired = bodies[i]->maxLifeTime > 0.0f && bodies[i]->currentLifeTime >= bodies[i]->maxLifeTime; // t ≥ t_max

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
                    Vector2 gravityForce = gravity * body->gravityScale * body->mass; // F = m * g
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

        ~PhysicsSimulation()
        {
            for (int i = 0; i < bodies.size(); i++)
            {
                delete bodies[i];
            }
        }

    private:
    // pointers, because PhysicsBody can't be copied (it owns its collider)
    std::vector<PhysicsBody*> bodies; // A container of all PhysicsBody in the simulation
};

// PhysicsBody bird; // = {Vector2{-1000, -1000,}, Vector2{ 0, 0 }};
PhysicsSimulation sim;
float margin = 0;
  // screenWidth = 1600 screenHeight = 1400
  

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

    Vector2 screenPos = { (float)screenWidth / 2, (float)screenHeight / 2 };

    PhysicsBody* ground = new PhysicsBody(new HalfPlane({ 0, -1 }), { (float)screenWidth / 2, (float)screenHeight - 25 }, { 0, 0 }, 0.0f, 0.0f, true);
    ground->bounce = 1.0f;
    sim.Add(ground);

    PhysicsBody* plane = new PhysicsBody(new HalfPlane({ 0, -1 }, 600.0f), {600, (float)screenHeight - 250}, { 0, 0 }, 0.0f, 0.0f, true, -1.0f, 0.7f, 0.3f, 1.0f);
    sim.Add(plane);

/*     PhysicsBody* plane2 = new PhysicsBody(new HalfPlane({ 1, -1 }, 250.f), {100, (float)screenHeight - 250}, { 0, 0 }, 0.0f, 0.0f, true);
    sim.Add(plane2);
    PhysicsBody* plane3 = new PhysicsBody(new HalfPlane({ -1, -1 }, 250.f), {1200, (float)screenHeight - 250}, { 0, 0 }, 0.0f, 0.0f, true);
    sim.Add(plane3); */

    const int BIRD_COUNT = 4;
    PhysicsBody* birds[BIRD_COUNT];
    Vector2 birdStart[BIRD_COUNT];
    float startMasses[BIRD_COUNT] = { 1.0f, 2.0f, 5.0f, 10.0f };
    float birdBounce = 0.6f;

    for (int i = 0; i < BIRD_COUNT; i++)
    {
        birdStart[i] = { 510.0f + i * 60.0f, (float)screenHeight - 700 };
        birds[i] = new PhysicsBody(new Circle(20.0f), birdStart[i], { 0, 0 }, 0.0f, 1.0f, false, -1.0f);
        birds[i]->mass = startMasses[i];
        birds[i]->dontDelete = true;
        sim.Add(birds[i]);
    }

    HalfPlane* planeShape = (HalfPlane*)plane->collider;
    
    while (!WindowShouldClose())
    {
        BeginDrawing();
            ClearBackground(Color{ 100, 100, 166, 225});
            
            // GUI
            DrawText("Game Physics - Massan Kudsia-Meade 101620204", 1000, 20, 20, BLACK);
            DrawRectangle(0, 0, 470, 490, Color{255, 255, 255, 20 });
            GuiSliderBar(Rectangle{200, 10, 150, 30}, "LaunchSpeed", TextFormat("%.2f", launchSpeed), &launchSpeed, 1.0f, 500.0f);
            GuiSliderBar(Rectangle{200, 50, 150, 30}, "LaunchAngle", TextFormat("%.2f", launchAngle), &launchAngle, -89.7f, 89);
            GuiSliderBar(Rectangle{200, 90, 150, 30}, "Gravity", TextFormat("%.2f", sim.gravity.y), &sim.gravity.y, -1000, 1000);
            GuiSliderBar(Rectangle{200, 130, 150, 30}, "Drag", TextFormat("%.2f", spawnDrag), &spawnDrag, 0, 10);
            GuiSliderBar(Rectangle{200, 170, 150, 30}, "Radius", TextFormat("%.2f", spawnRadius), &spawnRadius, 2, 50);
            GuiSliderBar(Rectangle{200, 210, 150, 30}, "Plane Angle", TextFormat("%.1f", planeShape->angle), &planeShape->angle, -90.0f, 90.0f);
            planeShape->SetAngle(planeShape->angle);
            GuiSliderBar(Rectangle{200, 250, 150, 30}, "Kinetic Friction", TextFormat("%.2f", plane->kineticFriction), &plane->kineticFriction, 0.0f, 1.0f);
            GuiSliderBar(Rectangle{200, 290, 150, 30}, "Static Friction", TextFormat("%.2f", plane->staticFriction), &plane->staticFriction, 0.0f, 1.0f);
            GuiSliderBar(Rectangle{200, 330, 150, 30}, "Birds Bounce", TextFormat("%.2f", birdBounce), &birdBounce, 0.0f, 1.0f);

            for (int i = 0; i < BIRD_COUNT; i++)
            {
                birds[i]->bounce = birdBounce;
            }

            for (int i = 0; i < BIRD_COUNT; i++)
            {
                GuiSliderBar(Rectangle{200, 370.0f + i * 40, 150, 30}, TextFormat("Mass %d", i + 1), TextFormat("%.1f", birds[i]->mass), &birds[i]->mass, 0.1f, 20.0f);
            }
            
            if (IsKeyPressed(KEY_R))
            {
                for (int i = 0; i < BIRD_COUNT; i++)
                {
                    birds[i]->position = birdStart[i];
                    birds[i]->velocity = { 0, 0 };
                    birds[i]->trail.clear();
                }
            }
            if (IsKeyDown(KEY_UP))
            {
                launchPosition.y -= launchPositionAdjustmentSpeed * GetFrameTime(); // y = y - speed * Δt
            }
            if (IsKeyDown(KEY_DOWN))
            {
                launchPosition.y += launchPositionAdjustmentSpeed * GetFrameTime(); // y = y + speed * Δt
            }

            Vector2 velocityPreview = { cosf(launchAngle * DEG2RAD) * launchSpeed, sinf(launchAngle * DEG2RAD) * launchSpeed }; // use speed and angle. v = speed * (cosθ, sinθ)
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
/*             if (IsKeyPressed(KEY_N))
            {

                Bird* birdTest2 = new Bird(new Circle(spawnRadius), {600, 500}, {0,0}, spawnDrag, 6.0f, 6.0f);
                birdTest2->mass = 10;
                sim.Add(birdTest2);
            } */
            
            sim.Update();
            sim.CheckCollisions();
            sim.Draw();

        EndDrawing();
    }

    CloseWindow();
    return 0;
}