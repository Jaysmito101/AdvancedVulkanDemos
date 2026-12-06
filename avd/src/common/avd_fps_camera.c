#include "common/avd_fps_camera.h"
#include "geom/avd_3d_matrices.h"

static AVD_Float PRIV_avdFpsCameraConstrainMovementComponent(
    AVD_Float position,
    AVD_Float movement,
    AVD_Float min,
    AVD_Float max)
{
    AVD_Float nextPosition = position + movement;
    if (nextPosition < min) {
        return min - position;
    }
    if (nextPosition > max) {
        return max - position;
    }
    return movement;
}

static void PRIV_avdFpsCameraConstrainMovement(AVD_FpsCamera *camera, AVD_Vector3 movement)
{
    AVD_ASSERT(camera != NULL);

    if (camera->freezeAxis[0]) {
        movement.x = 0.0f;
    } else if (camera->positionBoundsEnabled) {
        movement.x = PRIV_avdFpsCameraConstrainMovementComponent(
            camera->cameraPosition.x,
            movement.x,
            camera->positionBoundsMin.x,
            camera->positionBoundsMax.x);
    }
    if (camera->freezeAxis[1]) {
        movement.y = 0.0f;
    } else if (camera->positionBoundsEnabled) {
        movement.y = PRIV_avdFpsCameraConstrainMovementComponent(
            camera->cameraPosition.y,
            movement.y,
            camera->positionBoundsMin.y,
            camera->positionBoundsMax.y);
    }
    if (camera->freezeAxis[2]) {
        movement.z = 0.0f;
    } else if (camera->positionBoundsEnabled) {
        movement.z = PRIV_avdFpsCameraConstrainMovementComponent(
            camera->cameraPosition.z,
            movement.z,
            camera->positionBoundsMin.z,
            camera->positionBoundsMax.z);
    }

    camera->cameraPosition = avdVec3Add(camera->cameraPosition, movement);
}

static void PRIV_avdFpsCameraClampPositionToBounds(AVD_FpsCamera *camera)
{
    AVD_ASSERT(camera != NULL);
    if (!camera->positionBoundsEnabled) {
        return;
    }

    camera->cameraPosition.x = AVD_CLAMP(
        camera->cameraPosition.x,
        camera->positionBoundsMin.x,
        camera->positionBoundsMax.x);
    camera->cameraPosition.y = AVD_CLAMP(
        camera->cameraPosition.y,
        camera->positionBoundsMin.y,
        camera->positionBoundsMax.y);
    camera->cameraPosition.z = AVD_CLAMP(
        camera->cameraPosition.z,
        camera->positionBoundsMin.z,
        camera->positionBoundsMax.z);
}

static void PRIV_avdFpsCameraUpdate(AVD_FpsCamera *camera)
{
    AVD_ASSERT(camera != NULL);

    camera->cameraYaw   = AVD_CLAMP(camera->cameraYaw, camera->yawLimits.x, camera->yawLimits.y);
    camera->cameraPitch = AVD_CLAMP(camera->cameraPitch, camera->pitchLimits.x, camera->pitchLimits.y);
    camera->cameraRoll  = AVD_CLAMP(camera->cameraRoll, camera->rollLimits.x, camera->rollLimits.y);

    camera->cameraDirection = avdVec3(
        cosf(camera->cameraPitch) * sinf(camera->cameraYaw),
        sinf(camera->cameraPitch),
        cosf(camera->cameraPitch) * cosf(camera->cameraYaw));
    camera->cameraDirection = avdVec3Normalize(camera->cameraDirection);

    AVD_Vector3 right = avdVec3Normalize(avdVec3Cross(camera->cameraDirection, avdVec3(0.0f, 1.0f, 0.0f)));
    AVD_Vector3 up    = avdVec3Normalize(avdVec3Cross(right, camera->cameraDirection));
    if (camera->cameraRoll != 0.0f) {
        AVD_Float cosRoll = cosf(camera->cameraRoll);
        AVD_Float sinRoll = sinf(camera->cameraRoll);

        AVD_Vector3 rolledRight = avdVec3Add(avdVec3Scale(right, cosRoll), avdVec3Scale(up, -sinRoll));
        AVD_Vector3 rolledUp    = avdVec3Add(avdVec3Scale(right, sinRoll), avdVec3Scale(up, cosRoll));

        right = rolledRight;
        up    = rolledUp;
    }
    camera->matrix = avdMatLookAt(camera->cameraPosition, avdVec3Add(camera->cameraPosition, camera->cameraDirection), up);
}

void avdFpsCameraInit(AVD_FpsCamera *camera)
{
    AVD_ASSERT(camera != NULL);

    memset(camera, 0, sizeof(AVD_FpsCamera));
    camera->cameraDirection = avdVec3(0.0f, 0.0f, -1.0f);
    camera->cameraPosition  = avdVec3(0.0f, 0.0f, 0.0f);
    camera->cameraYaw       = 0.0f;
    camera->cameraPitch     = 0.0f;
    camera->cameraRoll      = 0.0f;
    camera->matrix          = avdMat4x4Identity();

    camera->pitchLimits = avdVec2(-AVD_PI * 0.45f, AVD_PI * 0.45f);
    camera->yawLimits   = avdVec2(-AVD_PI * 10.0f, AVD_PI * 10.0f);
    camera->rollLimits  = avdVec2(-AVD_PI, AVD_PI);

    camera->rotateSensitivity = 0.6f;
    camera->moveSpeed         = 0.5f;

    camera->freezeAxis[0] = false;
    camera->freezeAxis[1] = false;
    camera->freezeAxis[2] = false;
    camera->invertAxis[0] = false;
    camera->invertAxis[1] = false;
    camera->invertAxis[2] = false;

    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraSetPosition(AVD_FpsCamera *camera, AVD_Vector3 position)
{
    AVD_ASSERT(camera != NULL);
    if (!camera->freezeAxis[0])
        camera->cameraPosition.x = position.x;
    if (!camera->freezeAxis[1])
        camera->cameraPosition.y = position.y;
    if (!camera->freezeAxis[2])
        camera->cameraPosition.z = position.z;
    PRIV_avdFpsCameraClampPositionToBounds(camera);
    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraSetPositionBounds(AVD_FpsCamera *camera, AVD_Vector3 minimum, AVD_Vector3 maximum)
{
    AVD_ASSERT(camera != NULL);
    if (minimum.x > maximum.x || minimum.y > maximum.y || minimum.z > maximum.z) {
        AVD_ASSERT(minimum.x <= maximum.x && minimum.y <= maximum.y && minimum.z <= maximum.z);
        return;
    }

    camera->positionBoundsMin     = minimum;
    camera->positionBoundsMax     = maximum;
    camera->positionBoundsEnabled = true;
    PRIV_avdFpsCameraClampPositionToBounds(camera);
    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraClearPositionBounds(AVD_FpsCamera *camera)
{
    AVD_ASSERT(camera != NULL);
    camera->positionBoundsEnabled = false;
}

void avdFpsCameraSetPitchLimits(AVD_FpsCamera *camera, AVD_Vector2 limits)
{
    AVD_ASSERT(camera != NULL);
    if (limits.x > limits.y) {
        AVD_ASSERT(limits.x <= limits.y);
        return;
    }

    camera->pitchLimits = limits;
    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraSetYaw(AVD_FpsCamera *camera, AVD_Float yaw)
{
    AVD_ASSERT(camera != NULL);
    camera->cameraYaw = yaw;
    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraSetPitch(AVD_FpsCamera *camera, AVD_Float pitch)
{
    AVD_ASSERT(camera != NULL);
    camera->cameraPitch = pitch;
    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraSetRoll(AVD_FpsCamera *camera, AVD_Float roll)
{
    AVD_ASSERT(camera != NULL);
    camera->cameraRoll = roll;
    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraLookAt(AVD_FpsCamera *camera, AVD_Vector3 target, AVD_Vector3 up)
{
    AVD_ASSERT(camera != NULL);

    AVD_Vector3 direction = avdVec3Normalize(avdVec3Subtract(target, camera->cameraPosition));

    camera->cameraPitch = asinf(direction.y);
    camera->cameraYaw   = atan2f(direction.x, direction.z);

    AVD_Vector3 right     = avdVec3Normalize(avdVec3Cross(direction, avdVec3(0.0f, 1.0f, 0.0f)));
    AVD_Vector3 naturalUp = avdVec3Normalize(avdVec3Cross(right, direction));

    AVD_Vector3 upProjected = avdVec3Normalize(avdVec3Subtract(up, avdVec3Scale(direction, avdVec3Dot(up, direction))));

    AVD_Float dotProduct = avdVec3Dot(naturalUp, upProjected);
    AVD_Float crossY     = avdVec3Dot(avdVec3Cross(naturalUp, upProjected), direction);
    camera->cameraRoll   = atan2f(crossY, dotProduct);

    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraMoveForward(AVD_FpsCamera *camera, AVD_Float distance)
{
    AVD_ASSERT(camera != NULL);
    AVD_Vector3 delta = avdVec3Scale(camera->cameraDirection, distance);
    PRIV_avdFpsCameraConstrainMovement(camera, delta);
    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraMoveRight(AVD_FpsCamera *camera, AVD_Float distance)
{
    AVD_ASSERT(camera != NULL);
    AVD_Vector3 right = avdVec3Normalize(avdVec3Cross(camera->cameraDirection, avdVec3(0.0f, 1.0f, 0.0f)));
    AVD_Vector3 delta = avdVec3Scale(right, distance);
    PRIV_avdFpsCameraConstrainMovement(camera, delta);
    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraMoveUp(AVD_FpsCamera *camera, AVD_Float distance)
{
    AVD_ASSERT(camera != NULL);
    PRIV_avdFpsCameraConstrainMovement(camera, avdVec3(0.0f, distance, 0.0f));
    PRIV_avdFpsCameraUpdate(camera);
}

void avdFpsCameraOnInputEvent(AVD_FpsCamera *camera, AVD_InputEvent *event, AVD_Input *input)
{
    AVD_ASSERT(camera != NULL);
    AVD_ASSERT(event != NULL);
    AVD_ASSERT(input != NULL);

    AVD_Bool dirty = false;

    if (event->type == AVD_INPUT_EVENT_MOUSE_MOVE) {
        AVD_Float yawMult   = camera->invertAxis[1] ? -1.0f : 1.0f;
        AVD_Float pitchMult = camera->invertAxis[0] ? -1.0f : 1.0f;
        camera->cameraYaw += input->mouseDeltaX * camera->rotateSensitivity * yawMult;
        camera->cameraPitch -= input->mouseDeltaY * camera->rotateSensitivity * pitchMult;
        dirty = true;
    } else if (event->type == AVD_INPUT_EVENT_MOUSE_SCROLL) {
        AVD_Vector3 delta = avdVec3Scale(camera->cameraDirection, event->mouseScroll.y * camera->moveSpeed);
        PRIV_avdFpsCameraConstrainMovement(camera, delta);
        dirty = true;
    }

    if (dirty) {
        PRIV_avdFpsCameraUpdate(camera);
    }
}

void avdFpsCameraUpdate(AVD_FpsCamera *camera, AVD_Input *input, AVD_Float deltaTime)
{
    AVD_ASSERT(camera != NULL);
    AVD_ASSERT(input != NULL);

    AVD_Vector3 forward = camera->cameraDirection;
    AVD_Vector3 up      = avdVec3(0.0f, 1.0f, 0.0f);
    AVD_Vector3 right   = avdVec3Normalize(avdVec3Cross(forward, up));

    AVD_Bool dirty = false;

    if (camera->moveSpeed > 0.0f) {
        AVD_Vector3 delta = avdVec3(0.0f, 0.0f, 0.0f);
        if (input->keyState[GLFW_KEY_W])
            delta = avdVec3Add(delta, avdVec3Scale(forward, camera->moveSpeed));
        if (input->keyState[GLFW_KEY_S])
            delta = avdVec3Add(delta, avdVec3Scale(forward, -camera->moveSpeed));
        if (input->keyState[GLFW_KEY_A])
            delta = avdVec3Add(delta, avdVec3Scale(right, -camera->moveSpeed));
        if (input->keyState[GLFW_KEY_D])
            delta = avdVec3Add(delta, avdVec3Scale(right, camera->moveSpeed));
        if (input->keyState[GLFW_KEY_Q])
            delta = avdVec3Add(delta, avdVec3Scale(up, camera->moveSpeed));
        if (input->keyState[GLFW_KEY_E])
            delta = avdVec3Add(delta, avdVec3Scale(up, -camera->moveSpeed));
        if (delta.x != 0.0f || delta.y != 0.0f || delta.z != 0.0f) {
            PRIV_avdFpsCameraConstrainMovement(camera, avdVec3Scale(delta, deltaTime));
            dirty = true;
        }
    }

    if (camera->rotateSensitivity > 0.0f) {
        AVD_Float yawMult   = camera->invertAxis[1] ? -1.0f : 1.0f;
        AVD_Float pitchMult = camera->invertAxis[0] ? -1.0f : 1.0f;
        if (input->keyState[GLFW_KEY_UP]) {
            camera->cameraPitch += camera->rotateSensitivity * pitchMult * deltaTime;
            dirty = true;
        }
        if (input->keyState[GLFW_KEY_LEFT]) {
            camera->cameraYaw += camera->rotateSensitivity * yawMult * deltaTime;
            dirty = true;
        }
        if (input->keyState[GLFW_KEY_DOWN]) {
            camera->cameraPitch -= camera->rotateSensitivity * pitchMult * deltaTime;
            dirty = true;
        }
        if (input->keyState[GLFW_KEY_RIGHT]) {
            camera->cameraYaw -= camera->rotateSensitivity * yawMult * deltaTime;
            dirty = true;
        }
    }

    if (dirty) {
        PRIV_avdFpsCameraUpdate(camera);
    }
}
