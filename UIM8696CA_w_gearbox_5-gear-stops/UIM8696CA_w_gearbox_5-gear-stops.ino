#include <SPI.h>
#include <EEPROM.h>
#include <mcp_can.h>

// ============================================================
// UIM8696CA + 20:1 GEARBOX
// 5-POSITION TRANSMISSION
// ABSOLUTE POSITION RECOVERY
// REAL-TIME GEAR SELECTION
// ============================================================
//
// Gears:
//
//   P -> R -> N -> D -> L
//
// GEAR INPUTS - ACTIVE LOW:
//
//   Pin 3 = Park
//   Pin 4 = Reverse
//   Pin 5 = Neutral
//   Pin 6 = Drive
//   Pin 7 = Low
//
// Optocoupler ON  = Arduino pin LOW
// Optocoupler OFF = Arduino pin HIGH
//
// INPUT RULES:
//
//   Exactly 1 button active = valid gear selection
//   No buttons active        = idle / motor stopped
//   2 or more buttons active = invalid input / ignored
//
// ============================================================


// ============================================================
// DEBUG SETTINGS
// ============================================================

const bool DEBUG_CAN = true;


// ============================================================
// MCP2515
// ============================================================

const byte SPI_CS_PIN = 10;

const byte CAN_SPEED  = CAN_250KBPS;
const byte CLOCK_FREQ = MCP_8MHZ;

MCP_CAN CAN0(SPI_CS_PIN);


// ============================================================
// MOTOR
// ============================================================

const byte NODE_ID = 5;


// ============================================================
// GEAR INPUT PINS
// ============================================================

const byte PARK_SWITCH_PIN    = 3;
const byte REVERSE_SWITCH_PIN = 4;
const byte NEUTRAL_SWITCH_PIN = 5;
const byte DRIVE_SWITCH_PIN   = 6;
const byte LOW_SWITCH_PIN     = 7;


// ============================================================
// PROGRAMMING INPUT PINS - ACTIVE LOW (same as gear inputs)
// ============================================================
//
// A1 = Programming mode switch
// A2 = Jog forward  (positive direction)
// A3 = Jog reverse  (negative direction)
//
// ============================================================

const byte PROGRAM_SWITCH_PIN = A1;
const byte JOG_FORWARD_PIN    = A2;
const byte JOG_REVERSE_PIN    = A3;


// ============================================================
// TRANSMISSION PRESSURE INHIBITOR (A0)
// ============================================================
//
// 1-wire pressure sender on the transmission, to ground,
// read through the internal pull-up.
//
//   ~15-19        = stopped, or in N / P (no pressure)
//   ~300          = about 5 mph
//   1023          = driving (sender saturates above ~10-15 mph)
//
// Above INHIBITOR_LIMIT the car is considered moving and
// shifts into PARK or REVERSE are blocked, like the original
// 1958 Teletouch inhibitor switch.
//
// NEUTRAL, DRIVE and LOW are never blocked. Neutral must always
// be available. Note: in N the pressure drops to zero even at
// speed, so selecting N first and then P/R will NOT be blocked
// (same limitation as the original). A speed sensor would be
// needed to close that.
//
// A broken sender wire reads 1023 = inhibited (fail-safe).
//
// ============================================================

const byte INHIBITOR_PIN   = A0;
const int  INHIBITOR_LIMIT = 100;


// ============================================================
// GEAR DEFINITIONS
// ============================================================

const byte GEAR_COUNT = 5;

enum Gear
{
  GEAR_P = 0,
  GEAR_R = 1,
  GEAR_N = 2,
  GEAR_D = 3,
  GEAR_L = 4
};


// ============================================================
// SPECIAL INPUT STATES
// ============================================================
//
// -1 = no buttons pressed
// -2 = two or more buttons pressed
//
// ============================================================

#define NO_GEAR_REQUEST      -1
#define INVALID_GEAR_REQUEST -2


// ============================================================
// CURRENT GEAR STATE
// ============================================================
//
// The gear the motor is known to be sitting in.
//
// Set when a move completes (driver's move-complete
// notification, or a verified position read), and on power-up
// if the motor is already within tolerance of a gear.
//
// GEAR_UNKNOWN when a move was interrupted, failed, or the
// motor powered up between gears. In that state the next valid
// switch selection reads the position and moves.
//
// While the selected switch matches currentGear, loop() does
// nothing - no CAN traffic and no log output.
//
// ============================================================

#define GEAR_UNKNOWN -1

int currentGear = GEAR_UNKNOWN;


// ============================================================
// MOTOR CONNECTION STATE
// ============================================================
//
// false until the driver has acknowledged the enable command
// and answered a position read.
//
// Set back to false by any CAN send failure, failed position
// read, or move timeout (e.g. the driver lost power or came up
// after the Arduino). loop() then reconnects - re-initializing
// the MCP2515, re-enabling the motor and re-reading the
// position - before doing anything else.
//
// ============================================================

bool motorReady = false;

const unsigned long RECONNECT_DELAY_MS = 500;


// ============================================================
// PERIODIC POSITION CHECK
// ============================================================
//
// While idle, the actual motor position is read every
// POSITION_CHECK_MS and compared with currentGear, so the
// controller works from the real state of the motor instead of
// only its memory of the last move.
//
//   Position still matches currentGear -> nothing logged
//   Motor has moved off its gear       -> logged, and the next
//                                         loop moves it back
//   Read fails                         -> reconnect
//
// ============================================================

const unsigned long POSITION_CHECK_MS = 1000;

unsigned long lastPositionCheck = 0;


// ============================================================
// ABSOLUTE ENCODER GEAR POSITIONS
// ============================================================
//
// P =  96014
// R = 104014
// N = 112014
// D = 120014
// L = 128014
//
// ============================================================

int32_t gearPosition[GEAR_COUNT] =
{
   96014,     // P
  104014,     // R
  112014,     // N
  120014,     // D
  128014      // L
};


// ============================================================
// POSITION TOLERANCE
// ============================================================
//
// The driver's point-to-point move stops on its own at the
// exact target, so this only needs to absorb a few counts of
// settling. (It used to be 2500 and the code sent ST as soon as
// it got that close, which cut every move ~2000 counts short.)
//
// ============================================================

const int32_t POSITION_TOLERANCE = 50;


// ============================================================
// MOVE TIMEOUT
// ============================================================
//
// Safety net if the motor stalls or never reaches the target.
// Allowed time = expected travel time + this margin.
//
// ============================================================

const unsigned long MOVE_TIMEOUT_MARGIN_MS = 2000;


// ============================================================
// MOTOR SPEED
// ============================================================

const int32_t MOVE_SPEED = 16000;


// ============================================================
// PROGRAMMING (JOG) SETTINGS
// ============================================================
//
// Jogging is done as a series of small relative moves at a
// slow speed. Each step is JOG_STEP counts; while a jog
// switch is held the next step starts as soon as the previous
// one completes. Releasing the switch stops the motor within
// one step.
//
// JOG_LIMIT keeps a programming session from driving more than
// this far from the gear's stored position (gears are 8000
// counts apart), so a held jog switch can't run the mechanism
// into a hard stop or past a neighbouring gear. Run another
// session if a gear needs to move further.
//
// ============================================================

const int32_t JOG_SPEED = 2000;    // counts per second
const int32_t JOG_STEP  = 200;     // counts per step (~0.1 s)
const int32_t JOG_LIMIT = 6000;    // max counts from stored position

const unsigned long PROGRAM_DEBOUNCE_MS = 50;


// ============================================================
// TIMING
// ============================================================

const unsigned long SAFETY_WAIT_MS   = 100;
const unsigned long IDLE_LOOP_MS     = 10;


// ============================================================
// CAN COMMANDS
// ============================================================

#define CMD_MO 0x95
#define CMD_BG 0x96
#define CMD_ST 0x97
#define CMD_SP 0x9E
#define CMD_PR 0x9F
#define CMD_PA 0xA0


// Driver -> Arduino notification sent when a PTP move
// completes. Low byte of the RX CAN ID.
//
// Observed: RX ID=0x8508005A DATA=29 00 0C 77 01 00
//           bytes 2-5 = final position (little-endian)

#define CW_NOTIFY 0x5A


// ============================================================
// CAN ID
// ============================================================

uint32_t canID(byte command)
{
  return 0x04280000UL | command;
}


// ============================================================
// GEAR NAME
// ============================================================

const char* gearName(int gear)
{
  switch (gear)
  {
    case GEAR_P: return "P";
    case GEAR_R: return "R";
    case GEAR_N: return "N";
    case GEAR_D: return "D";
    case GEAR_L: return "L";
  }

  return "?";
}


// ============================================================
// SEND CAN
// ============================================================

byte sendCAN(uint32_t id, byte len, byte *data)
{
  byte result = CAN0.sendMsgBuf(
    id,
    1,
    len,
    data
  );

  // No node acknowledged the frame (driver off / not ready).

  if (result != CAN_OK)
    motorReady = false;

  return result;
}


// ============================================================
// PRINT CAN FRAME
// ============================================================

void printCAN(
  const __FlashStringHelper *prefix,
  unsigned long id,
  byte len,
  byte *data)
{
  if (!DEBUG_CAN)
    return;

  Serial.print(prefix);
  Serial.print(F(" ID=0x"));
  Serial.print(id, HEX);
  Serial.print(F(" DATA="));

  for (byte i = 0; i < len; i++)
  {
    if (data[i] < 0x10)
      Serial.print('0');

    Serial.print(data[i], HEX);
    Serial.print(' ');
  }

  Serial.println();
}


// ============================================================
// WAIT FOR CAN
// ============================================================

bool waitForCAN(
  unsigned long timeout,
  unsigned long &rxID,
  byte &len,
  byte *data)
{
  unsigned long start = millis();

  while (millis() - start < timeout)
  {
    if (CAN0.checkReceive() == CAN_MSGAVAIL)
    {
      CAN0.readMsgBuf(
        &rxID,
        &len,
        data
      );

      return true;
    }
  }

  return false;
}


// ============================================================
// PRINT RESPONSE
// ============================================================

void printResponse(
  unsigned long rxID,
  byte len,
  byte *data)
{
  if (!DEBUG_CAN)
    return;

  printCAN(
    F("RX"),
    rxID,
    len,
    data
  );
}


// ============================================================
// ENABLE MOTOR
// ============================================================

bool enableMotor()
{
  byte data[1] = { 0x01 };

  uint32_t id = canID(CMD_MO);

  Serial.println(F("ENABLE MOTOR"));

  printCAN(F("TX"), id, 1, data);

  byte result = sendCAN(id, 1, data);

  if (result != CAN_OK)
  {
    Serial.print(F("ENABLE TX ERROR = "));
    Serial.println(result);
    return false;
  }

  // Wait for the driver's MO acknowledgement
  // (RX ID low byte 0x15, DATA=01).

  unsigned long start = millis();

  while (millis() - start < 500)
  {
    unsigned long rxID;
    byte len;
    byte rxData[8];

    if (!waitForCAN(500 - (millis() - start), rxID, len, rxData))
      break;

    printResponse(rxID, len, rxData);

    if ((rxID & 0xFF) == (CMD_MO & 0x7F))
      return true;
  }

  Serial.println(F("NO ENABLE ACK FROM DRIVER"));

  return false;
}


// ============================================================
// INITIALIZE CAN CONTROLLER
// ============================================================
//
// Safe to call repeatedly. Re-initializing resets the MCP2515,
// which also clears any transmit that got stuck retrying while
// the driver was powered off.
//
// ============================================================

bool initCAN()
{
  if (CAN0.begin(
        MCP_ANY,
        CAN_SPEED,
        CLOCK_FREQ) != CAN_OK)
  {
    Serial.println(F("MCP2515 INIT FAILED"));
    return false;
  }

  CAN0.setMode(MCP_NORMAL);

  Serial.println(F("MCP2515 OK"));

  return true;
}


// ============================================================
// READ ABSOLUTE POSITION
// ============================================================

// verbose = false suppresses the per-frame debug output, for
// the background position check that runs every second.

bool readAbsolutePositionEx(int32_t &position, bool verbose)
{
  const byte MAX_ATTEMPTS = 3;

  uint32_t id = canID(CMD_PA);

  for (byte attempt = 1; attempt <= MAX_ATTEMPTS; attempt++)
  {
    byte result = sendCAN(id, 0, NULL);

    if (result != CAN_OK)
    {
      delay(10);
      continue;
    }

    unsigned long start = millis();

    while (millis() - start < 250)
    {
      if (CAN0.checkReceive() == CAN_MSGAVAIL)
      {
        unsigned long rxID;
        byte len;
        byte rxData[8];

        CAN0.readMsgBuf(&rxID, &len, rxData);

        if (verbose)
          printResponse(rxID, len, rxData);

        // Position response should contain 4 bytes.

        if (len != 4)
          continue;

        uint32_t raw =
          ((uint32_t)rxData[0]) |
          ((uint32_t)rxData[1] << 8) |
          ((uint32_t)rxData[2] << 16) |
          ((uint32_t)rxData[3] << 24);

        position = (int32_t)raw;

        if (DEBUG_CAN && verbose)
        {
          Serial.print(F("ABS POSITION = "));
          Serial.println(position);
        }

        return true;
      }
    }
  }

  Serial.println(F("ERROR: ABS POSITION READ FAILED"));

  motorReady = false;

  return false;
}


bool readAbsolutePosition(int32_t &position)
{
  return readAbsolutePositionEx(position, true);
}


// ============================================================
// DRAIN CAN RX
// ============================================================
//
// Discard any frames still waiting in the MCP2515 (old acks or
// an old move-complete notification) so they can't be mistaken
// for the result of the next move.
//
// ============================================================

void drainCAN()
{
  unsigned long rxID;
  byte len;
  byte rxData[8];

  while (CAN0.checkReceive() == CAN_MSGAVAIL)
  {
    CAN0.readMsgBuf(&rxID, &len, rxData);
    printResponse(rxID, len, rxData);
  }
}


// ============================================================
// DETERMINE CURRENT GEAR
// ============================================================
//
// Returns the gear whose position is within POSITION_TOLERANCE
// of encoderPosition, or GEAR_UNKNOWN if the motor is between
// gears.
//
// ============================================================

int determineGear(int32_t encoderPosition)
{
  return determineGearEx(encoderPosition, true);
}


int determineGearEx(int32_t encoderPosition, bool verbose)
{
  byte bestGear = 0;

  int32_t bestError = 2147483647L;

  for (byte i = 0; i < GEAR_COUNT; i++)
  {
    int32_t error =
      encoderPosition - gearPosition[i];

    if (error < 0)
      error = -error;

    if (error < bestError)
    {
      bestError = error;
      bestGear = i;
    }
  }

  if (DEBUG_CAN && verbose)
  {
    Serial.print(F("POSITION "));
    Serial.print(encoderPosition);
    Serial.print(F(" -> NEAREST "));
    Serial.print(gearName(bestGear));
    Serial.print(F(" (ERROR "));
    Serial.print(bestError);
    Serial.println(F(")"));
  }

  if (bestError > POSITION_TOLERANCE)
    return GEAR_UNKNOWN;

  return bestGear;
}


// ============================================================
// SET RELATIVE POSITION
// ============================================================

bool setRelativePosition(int32_t pulses)
{
  byte data[4];

  data[0] = (byte)(pulses);
  data[1] = (byte)(pulses >> 8);
  data[2] = (byte)(pulses >> 16);
  data[3] = (byte)(pulses >> 24);

  uint32_t id = canID(CMD_PR);

  printCAN(F("TX"), id, 4, data);

  byte result = sendCAN(id, 4, data);

  if (result != CAN_OK)
  {
    Serial.print(F("PR ERROR = "));
    Serial.println(result);
    return false;
  }

  return true;
}


// ============================================================
// SET POINT-TO-POINT SPEED
// ============================================================

bool setPTPSpeed(int32_t speed)
{
  byte data[4];

  data[0] = (byte)(speed);
  data[1] = (byte)(speed >> 8);
  data[2] = (byte)(speed >> 16);
  data[3] = (byte)(speed >> 24);

  uint32_t id = canID(CMD_SP);

  printCAN(F("TX"), id, 4, data);

  byte result = sendCAN(id, 4, data);

  if (result != CAN_OK)
  {
    Serial.print(F("SP ERROR = "));
    Serial.println(result);
    return false;
  }

  return true;
}


// ============================================================
// BEGIN MOTION
// ============================================================

bool beginMotion()
{
  uint32_t id = canID(CMD_BG);

  printCAN(F("TX"), id, 0, NULL);

  byte result = sendCAN(id, 0, NULL);

  if (result != CAN_OK)
  {
    Serial.print(F("BG ERROR = "));
    Serial.println(result);
    return false;
  }

  return true;
}


// ============================================================
// STOP MOTION
// ============================================================

bool stopMotion()
{
  uint32_t id = canID(CMD_ST);

  if (DEBUG_CAN)
    Serial.println(F("STOP"));

  printCAN(F("TX"), id, 0, NULL);

  byte result = sendCAN(id, 0, NULL);

  if (result != CAN_OK)
  {
    Serial.print(F("ST ERROR = "));
    Serial.println(result);
    return false;
  }

  return true;
}


// ============================================================
// GET REQUESTED GEAR
// ============================================================
//
// Reads all five gear inputs.
//
// Returns:
//
//   0 through 4 = exactly one valid gear selected
//   -1          = no buttons active
//   -2          = two or more buttons active
//
// Multiple simultaneous buttons are intentionally treated as
// INVALID rather than selecting a gear.
//
// ============================================================

int getRequestedGear()
{
  int selectedGear = NO_GEAR_REQUEST;
  byte activeCount = 0;


  if (digitalRead(PARK_SWITCH_PIN) == LOW)
  {
    selectedGear = GEAR_P;
    activeCount++;
  }


  if (digitalRead(REVERSE_SWITCH_PIN) == LOW)
  {
    selectedGear = GEAR_R;
    activeCount++;
  }


  if (digitalRead(NEUTRAL_SWITCH_PIN) == LOW)
  {
    selectedGear = GEAR_N;
    activeCount++;
  }


  if (digitalRead(DRIVE_SWITCH_PIN) == LOW)
  {
    selectedGear = GEAR_D;
    activeCount++;
  }


  if (digitalRead(LOW_SWITCH_PIN) == LOW)
  {
    selectedGear = GEAR_L;
    activeCount++;
  }


  // No buttons pressed.

  if (activeCount == 0)
    return NO_GEAR_REQUEST;


  // Exactly one valid gear selection.

  if (activeCount == 1)
    return selectedGear;


  // Two or more buttons pressed.
  //
  // Ignore this condition to prevent accidental gear changes.

  return INVALID_GEAR_REQUEST;
}


// ============================================================
// GEAR REQUEST CHANGED
// ============================================================
//
// A multiple-button condition does NOT interrupt a move.
//
// This is important:
//
// If someone presses two Teletouch buttons at once, the
// controller ignores the invalid combination and continues
// toward its current target.
//
// ============================================================

bool gearRequestChanged(int originalRequest)
{
  int newRequest = getRequestedGear();


  // Two or more buttons pressed:
  // ignore completely.

  if (newRequest == INVALID_GEAR_REQUEST)
    return false;


  // No button pressed:
  // current gear move is cancelled.

  if (newRequest == NO_GEAR_REQUEST)
    return true;


  // A valid but different gear was selected.

  return newRequest != originalRequest;
}


// ============================================================
// MOVE TO GEAR
// ============================================================
//
// Returns:
//
//   true  = target reached
//   false = interrupted or error
//
// During motion:
//
//   Same gear remains selected:
//     Continue moving.
//
//   Different single gear selected:
//     Stop and let loop() redirect to the new gear.
//
//   No buttons selected:
//     Stop.
//
//   Two or more buttons selected:
//     Ignore and continue toward the current target.
//
// ============================================================

bool moveToGear(
  int32_t startingPosition,
  byte targetGear,
  int originalRequest)
{
  int32_t targetPosition =
    gearPosition[targetGear];

  int32_t delta =
    targetPosition - startingPosition;


  Serial.println();

  Serial.print(F("MOVE TO "));
  Serial.println(gearName(targetGear));

  Serial.print(F("START POSITION: "));
  Serial.println(startingPosition);

  Serial.print(F("TARGET POSITION: "));
  Serial.println(targetPosition);

  Serial.print(F("DELTA: "));
  Serial.println(delta);


  // Already at target.

  if (abs(delta) <= POSITION_TOLERANCE)
  {
    Serial.println(F("ALREADY AT TARGET"));
    return true;
  }


  // Check before commanding movement.

  if (gearRequestChanged(originalRequest))
  {
    Serial.println(F("GEAR REQUEST CHANGED BEFORE MOVE"));
    return false;
  }


  // Clear stale frames so an old move-complete notification
  // can't end this move early.

  drainCAN();


  // Set movement distance.

  if (!setRelativePosition(delta))
    return false;


  if (gearRequestChanged(originalRequest))
  {
    stopMotion();
    return false;
  }


  // Set movement speed.

  if (!setPTPSpeed(MOVE_SPEED))
    return false;


  if (gearRequestChanged(originalRequest))
  {
    stopMotion();
    return false;
  }


  // Start motor movement.

  if (!beginMotion())
    return false;


  Serial.println(F("MOTION STARTED"));


  unsigned long moveStart = millis();

  unsigned long moveTimeout =
    (unsigned long)(((int64_t)abs(delta) * 1000) / MOVE_SPEED)
    + MOVE_TIMEOUT_MARGIN_MS;

  // No position polling during the move. The driver ends the
  // PTP move itself (no ST needed) and sends a move-complete
  // notification (CW 0x5A) carrying the final position.
  //
  // If that notification never arrives, the timeout below
  // falls back to a single position read.

  while (true)
  {
    // Check inputs continuously.

    if (gearRequestChanged(originalRequest))
    {
      Serial.println(F("VALID GEAR REQUEST CHANGED - STOPPING"));

      stopMotion();

      delay(SAFETY_WAIT_MS);

      return false;
    }


    // Watch for the move-complete notification.
    // Other frames (PR / SP acks) are logged and ignored.

    if (CAN0.checkReceive() == CAN_MSGAVAIL)
    {
      unsigned long rxID;
      byte len;
      byte rxData[8];

      CAN0.readMsgBuf(&rxID, &len, rxData);

      printResponse(rxID, len, rxData);

      if ((rxID & 0xFF) == CW_NOTIFY && len >= 6)
      {
        int32_t finalPosition = (int32_t)(
          ((uint32_t)rxData[2]) |
          ((uint32_t)rxData[3] << 8) |
          ((uint32_t)rxData[4] << 16) |
          ((uint32_t)rxData[5] << 24));

        int32_t error =
          finalPosition - targetPosition;

        if (abs(error) <= POSITION_TOLERANCE)
        {
          Serial.print(F("ARRIVED: "));
          Serial.print(gearName(targetGear));
          Serial.print(F(" AT "));
          Serial.print(finalPosition);
          Serial.print(F(" (ERROR "));
          Serial.print(error);
          Serial.println(F(")"));

          return true;
        }

        // Driver says the move ended, but not at the target.

        Serial.print(F("MOVE ENDED OFF TARGET AT "));
        Serial.print(finalPosition);
        Serial.print(F(" (ERROR "));
        Serial.print(error);
        Serial.println(F(")"));

        stopMotion();

        delay(SAFETY_WAIT_MS);

        return false;
      }
    }


    // Timeout: no notification. Check the position once
    // before declaring a failure.

    if (millis() - moveStart > moveTimeout)
    {
      Serial.println(F("NO MOVE-COMPLETE NOTIFICATION - CHECKING POSITION"));

      int32_t finalPosition;

      if (readAbsolutePosition(finalPosition) &&
          abs(finalPosition - targetPosition) <= POSITION_TOLERANCE)
      {
        Serial.print(F("ARRIVED (VERIFIED BY READ): "));
        Serial.print(gearName(targetGear));
        Serial.print(F(" AT "));
        Serial.println(finalPosition);

        return true;
      }

      Serial.println(F("MOVE TIMEOUT - STOPPING"));

      stopMotion();

      // Driver may have reset (e.g. lost power) and come back
      // disabled. Reconnect before the next move.

      motorReady = false;

      delay(SAFETY_WAIT_MS);

      return false;
    }


    // Keep input response reasonably fast.

    delay(2);
  }
}


// ============================================================
// EEPROM GEAR POSITION STORAGE
// ============================================================
//
// Programmed gear positions are stored in EEPROM so they
// survive power-off. If the EEPROM is blank or corrupt, the
// default positions in gearPosition[] are used.
//
// ============================================================

const uint16_t EEPROM_MAGIC   = 0xED58;   // "Edsel '58"
const int      EEPROM_ADDRESS = 0;

struct StoredPositions
{
  uint16_t magic;
  int32_t  position[GEAR_COUNT];
  uint8_t  checksum;
};


// Explicit prototype so the Arduino IDE doesn't generate one
// above the struct definition.

uint8_t positionsChecksum(const StoredPositions &s);


uint8_t positionsChecksum(const StoredPositions &s)
{
  const uint8_t *p = (const uint8_t *)&s;

  uint8_t sum = 0;

  for (size_t i = 0; i < offsetof(StoredPositions, checksum); i++)
    sum = (uint8_t)((sum << 1) | (sum >> 7)) ^ p[i];

  return sum;
}


void printGearPositions()
{
  for (byte i = 0; i < GEAR_COUNT; i++)
  {
    Serial.print(F("  "));
    Serial.print(gearName(i));
    Serial.print(F(" = "));
    Serial.println(gearPosition[i]);
  }
}


void loadGearPositions()
{
  StoredPositions s;

  EEPROM.get(EEPROM_ADDRESS, s);

  if (s.magic == EEPROM_MAGIC &&
      s.checksum == positionsChecksum(s))
  {
    for (byte i = 0; i < GEAR_COUNT; i++)
      gearPosition[i] = s.position[i];

    Serial.println(F("GEAR POSITIONS LOADED FROM EEPROM:"));
  }
  else
  {
    Serial.println(F("NO SAVED POSITIONS - USING DEFAULTS:"));
  }

  printGearPositions();
}


void saveGearPositions()
{
  StoredPositions s;

  s.magic = EEPROM_MAGIC;

  for (byte i = 0; i < GEAR_COUNT; i++)
    s.position[i] = gearPosition[i];

  s.checksum = positionsChecksum(s);

  // EEPROM.put only rewrites bytes that changed.

  EEPROM.put(EEPROM_ADDRESS, s);

  Serial.println(F("GEAR POSITIONS SAVED TO EEPROM:"));

  printGearPositions();
}


// ============================================================
// PRESSURE INHIBITOR
// ============================================================

int inhibitorValue = 1023;

bool inhibitedState = false;

int lastBlockedGear = NO_GEAR_REQUEST;


// Reads the transmission pressure sender. Returns true while
// the car is moving (P/R must not be selected). Logs each
// change between moving and stopped.

bool isInhibited()
{
  inhibitorValue = analogRead(INHIBITOR_PIN);

  bool inhibited = inhibitorValue > INHIBITOR_LIMIT;

  if (inhibited != inhibitedState)
  {
    inhibitedState = inhibited;

    Serial.println();
    Serial.print(inhibited
      ? F("INHIBITOR ON - VEHICLE MOVING (PRESSURE ")
      : F("INHIBITOR OFF - VEHICLE STOPPED (PRESSURE "));
    Serial.print(inhibitorValue);
    Serial.println(F(")"));
  }

  return inhibited;
}


// ============================================================
// PROGRAMMING INPUTS
// ============================================================

bool programSwitchOn()
{
  return digitalRead(PROGRAM_SWITCH_PIN) == LOW;
}


// Program switch must read OFF continuously for
// PROGRAM_DEBOUNCE_MS before it counts as turned off, so a
// bouncing contact can't trigger an accidental save.

bool programSwitchStableOff()
{
  unsigned long start = millis();

  while (millis() - start < PROGRAM_DEBOUNCE_MS)
  {
    if (programSwitchOn())
      return false;
  }

  return true;
}


// Returns +1 (forward), -1 (reverse) or 0 (none / both).

int jogDirection()
{
  bool fwd = digitalRead(JOG_FORWARD_PIN) == LOW;
  bool rev = digitalRead(JOG_REVERSE_PIN) == LOW;

  if (fwd && !rev) return 1;
  if (rev && !fwd) return -1;

  return 0;
}


// ============================================================
// JOG ONE STEP
// ============================================================
//
// Moves JOG_STEP counts in the given direction at JOG_SPEED
// and waits for the driver's move-complete notification.
//
// Returns true and the final position on success.
//
// ============================================================

bool jogStep(int direction, int32_t &position)
{
  drainCAN();

  if (!setRelativePosition(direction * JOG_STEP))
    return false;

  if (!setPTPSpeed(JOG_SPEED))
    return false;

  if (!beginMotion())
    return false;


  unsigned long start = millis();

  unsigned long timeout =
    (unsigned long)((JOG_STEP * 1000L) / JOG_SPEED) + 1000;


  while (millis() - start < timeout)
  {
    if (CAN0.checkReceive() != CAN_MSGAVAIL)
      continue;

    unsigned long rxID;
    byte len;
    byte rxData[8];

    CAN0.readMsgBuf(&rxID, &len, rxData);

    printResponse(rxID, len, rxData);

    if ((rxID & 0xFF) == CW_NOTIFY && len >= 6)
    {
      position = (int32_t)(
        ((uint32_t)rxData[2]) |
        ((uint32_t)rxData[3] << 8) |
        ((uint32_t)rxData[4] << 16) |
        ((uint32_t)rxData[5] << 24));

      return true;
    }
  }


  // No notification: stop, then read where we ended up.

  stopMotion();

  delay(SAFETY_WAIT_MS);

  return readAbsolutePosition(position);
}


// ============================================================
// PROGRAMMING SESSION
// ============================================================
//
// Entered from loop() when the programming switch is ON and
// exactly one gear switch is ON with the motor sitting in that
// gear.
//
//   A2 held           -> jog forward slowly
//   A3 held           -> jog reverse slowly
//   Program switch OFF (gear still ON)
//                     -> SAVE current position for this gear
//   All gear switches OFF, or a different gear selected
//                     -> CANCEL (nothing saved)
//   2+ gear switches  -> ignored (session continues)
//   Power off         -> CANCEL (nothing was written)
//
// ============================================================

void runProgramming(byte gear)
{
  int32_t storedPosition = gearPosition[gear];
  int32_t position;

  if (!readAbsolutePosition(position))
  {
    Serial.println(F("PROGRAM: POSITION READ FAILED"));
    currentGear = GEAR_UNKNOWN;
    return;
  }


  Serial.println();
  Serial.print(F("=== PROGRAM MODE: "));
  Serial.print(gearName(gear));
  Serial.println(F(" ==="));
  Serial.print(F("STORED POSITION: "));
  Serial.println(storedPosition);
  Serial.println(F("A2/A3 = JOG, PROGRAM OFF = SAVE, GEAR OFF = CANCEL"));


  while (true)
  {
    // ---- Cancel: lost contact with the driver ----

    if (!motorReady)
    {
      Serial.println(F("PROGRAM CANCELLED - MOTOR CONNECTION LOST"));
      currentGear = GEAR_UNKNOWN;
      return;
    }


    // ---- Cancel: gear switch released or changed ----

    int request = getRequestedGear();

    if (request != INVALID_GEAR_REQUEST && request != gear)
    {
      Serial.println(F("PROGRAM CANCELLED - GEAR SWITCH CHANGED"));
      Serial.print(F("POSITION FOR "));
      Serial.print(gearName(gear));
      Serial.print(F(" UNCHANGED: "));
      Serial.println(storedPosition);

      // Motor may have been jogged off the stored position.
      // Unknown gear forces a normal move on the next selection.

      currentGear = GEAR_UNKNOWN;
      return;
    }


    // ---- Save: program switch turned off, gear still on ----

    if (!programSwitchOn() &&
        programSwitchStableOff() &&
        getRequestedGear() == gear)
    {
      int32_t savedPosition;

      if (!readAbsolutePosition(savedPosition))
      {
        Serial.println(F("PROGRAM: POSITION READ FAILED - NOT SAVED"));
        currentGear = GEAR_UNKNOWN;
        return;
      }

      gearPosition[gear] = savedPosition;

      saveGearPositions();

      Serial.print(F("PROGRAM SAVED: "));
      Serial.print(gearName(gear));
      Serial.print(F(" "));
      Serial.print(storedPosition);
      Serial.print(F(" -> "));
      Serial.println(savedPosition);

      currentGear = gear;
      return;
    }


    // ---- Jog ----

    int direction = jogDirection();

    if (direction != 0)
    {
      int32_t next = position + direction * JOG_STEP;

      if (abs(next - storedPosition) > JOG_LIMIT)
      {
        // At the limit. Report once per press.

        static int32_t lastLimitPosition = 0x7FFFFFFF;

        if (lastLimitPosition != position)
        {
          lastLimitPosition = position;
          Serial.println(F("JOG LIMIT REACHED"));
        }
      }
      else if (jogStep(direction, position))
      {
        Serial.print(F("JOG POSITION: "));
        Serial.print(position);
        Serial.print(F(" (OFFSET "));
        Serial.print(position - storedPosition);
        Serial.println(F(")"));
      }
      else
      {
        Serial.println(F("JOG FAILED"));
        stopMotion();
        delay(SAFETY_WAIT_MS);
      }
    }


    delay(IDLE_LOOP_MS);
  }
}


// ============================================================
// CONNECT TO MOTOR
// ============================================================
//
// Retries until the driver answers:
//
//   1. Initialize the MCP2515
//   2. Enable the motor and wait for the driver's ack
//   3. Read the absolute position
//
// Then recovers currentGear from that position.
//
// Never gives up. In the car the 12V->24V boost converter and
// the driver can come up after the Arduino (or drop out while
// cranking), so the controller just keeps trying until the
// driver is ready instead of needing a power cycle.
//
// ============================================================

void connectMotor()
{
  unsigned int attempt = 0;

  while (true)
  {
    attempt++;

    Serial.println();
    Serial.print(F("CONNECTING TO MOTOR - ATTEMPT "));
    Serial.println(attempt);

    int32_t encoderPosition;

    if (initCAN())
    {
      delay(100);

      if (enableMotor())
      {
        delay(100);

        if (readAbsolutePosition(encoderPosition))
        {
          motorReady = true;

          currentGear =
            determineGear(encoderPosition);

          Serial.println(F("MOTOR CONNECTED"));

          if (currentGear == GEAR_UNKNOWN)
          {
            Serial.println(F("RECOVERED GEAR: NONE (BETWEEN GEARS)"));
            Serial.println(F("WILL MOVE ON FIRST VALID SELECTION"));
          }
          else
          {
            Serial.print(F("RECOVERED GEAR: "));
            Serial.println(gearName(currentGear));
          }

          return;
        }
      }
    }

    delay(RECONNECT_DELAY_MS);
  }
}


// ============================================================
// VERIFY POSITION
// ============================================================
//
// Reads the actual position (quietly) and updates currentGear
// to match reality. Only logs when something has changed.
//
// ============================================================

void verifyPosition()
{
  int32_t position;

  if (!readAbsolutePositionEx(position, false))
    return;   // motorReady is now false; loop() reconnects.

  int actualGear =
    determineGearEx(position, false);

  if (actualGear == currentGear)
    return;

  Serial.println();
  Serial.print(F("POSITION CHECK: EXPECTED "));
  Serial.print(currentGear == GEAR_UNKNOWN ? "NONE" : gearName(currentGear));
  Serial.print(F(", MOTOR AT "));
  Serial.print(position);
  Serial.print(F(" = "));
  Serial.println(actualGear == GEAR_UNKNOWN ? "BETWEEN GEARS" : gearName(actualGear));

  currentGear = actualGear;
}


// ============================================================
// SETUP
// ============================================================

void setup()
{
  Serial.begin(115200);


  // Configure active-LOW optocoupler inputs.

  pinMode(PARK_SWITCH_PIN, INPUT_PULLUP);
  pinMode(REVERSE_SWITCH_PIN, INPUT_PULLUP);
  pinMode(NEUTRAL_SWITCH_PIN, INPUT_PULLUP);
  pinMode(DRIVE_SWITCH_PIN, INPUT_PULLUP);
  pinMode(LOW_SWITCH_PIN, INPUT_PULLUP);

  pinMode(PROGRAM_SWITCH_PIN, INPUT_PULLUP);
  pinMode(JOG_FORWARD_PIN, INPUT_PULLUP);
  pinMode(JOG_REVERSE_PIN, INPUT_PULLUP);

  pinMode(INHIBITOR_PIN, INPUT_PULLUP);


  delay(1000);


  Serial.println();
  Serial.println(F("================================"));
  Serial.println(F("UIM8696CA GEAR CONTROLLER"));
  Serial.println(F("REAL-TIME GEAR CONTROL"));
  Serial.println(F("================================"));

  Serial.println(F("GEAR INPUTS - ACTIVE LOW:"));
  Serial.println(F("Pin 3 = PARK"));
  Serial.println(F("Pin 4 = REVERSE"));
  Serial.println(F("Pin 5 = NEUTRAL"));
  Serial.println(F("Pin 6 = DRIVE"));
  Serial.println(F("Pin 7 = LOW"));

  Serial.println();
  Serial.println(F("1 BUTTON  = VALID GEAR REQUEST"));
  Serial.println(F("0 BUTTONS = IDLE / STOPPED"));
  Serial.println(F("2+ BUTTONS = IGNORE / HOLD CURRENT TARGET"));


  Serial.println();
  Serial.println(F("A1 = PROGRAM MODE, A2 = JOG FWD, A3 = JOG REV"));
  Serial.print(F("A0 = PRESSURE INHIBITOR, P/R BLOCKED ABOVE "));
  Serial.println(INHIBITOR_LIMIT);
  Serial.println();


  // Load programmed gear positions (or defaults).

  loadGearPositions();

  Serial.println();


  // Initialize CAN, enable the motor and recover the current
  // gear. Retries until the driver is ready.

  connectMotor();

  Serial.println(F("WAITING FOR GEAR SELECTION"));
}


// ============================================================
// LOOP
// ============================================================

void loop()
{
  // Lost contact with the driver (CAN send failed, position
  // read failed or a move timed out): reconnect first.

  if (!motorReady)
  {
    Serial.println(F("MOTOR CONNECTION LOST - RECONNECTING"));

    connectMotor();

    lastPositionCheck = millis();
  }


  // Periodically confirm the motor is really where we think
  // it is. If it isn't, currentGear is corrected and the code
  // below moves it to the selected gear.

  if (millis() - lastPositionCheck >= POSITION_CHECK_MS)
  {
    lastPositionCheck = millis();

    verifyPosition();

    if (!motorReady)
      return;
  }


  int requestedGear =
    getRequestedGear();


  // ==========================================================
  // NO BUTTONS ACTIVE
  // ==========================================================
  //
  // Idle.
  // No Demo mode.
  //
  // ==========================================================

  if (requestedGear == NO_GEAR_REQUEST)
  {
    delay(IDLE_LOOP_MS);
    return;
  }


  // ==========================================================
  // MULTIPLE BUTTONS ACTIVE
  // ==========================================================
  //
  // Invalid input.
  //
  // When idle, do nothing.
  //
  // During movement, this state is ignored by
  // gearRequestChanged(), allowing the current move to continue.
  //
  // ==========================================================

  if (requestedGear == INVALID_GEAR_REQUEST)
  {
    delay(IDLE_LOOP_MS);
    return;
  }


  // ==========================================================
  // EXACTLY ONE VALID GEAR SELECTED
  // ==========================================================


  // Already sitting in the selected gear.
  //
  // If the programming switch is ON, start a programming
  // session for this gear. Otherwise nothing to do - no CAN
  // traffic, no log output.
  //
  // If the programming switch is ON but the motor is not in
  // the selected gear yet, the normal move below runs first;
  // programming starts on the next pass once it has arrived.

  if (requestedGear == currentGear)
  {
    // No programming while the car is moving.

    if (programSwitchOn() && !isInhibited())
      runProgramming(requestedGear);

    delay(IDLE_LOOP_MS);
    return;
  }


  // ==========================================================
  // PRESSURE INHIBITOR
  // ==========================================================
  //
  // Car is moving: hold the current gear instead of shifting
  // into PARK or REVERSE. The request stays latched by the
  // switch, so the shift happens automatically once the
  // pressure drops (car below ~5 mph), as in the original
  // controller.
  //
  // ==========================================================

  if ((requestedGear == GEAR_P || requestedGear == GEAR_R) &&
      isInhibited())
  {
    if (lastBlockedGear != requestedGear)
    {
      lastBlockedGear = requestedGear;

      Serial.println();
      Serial.print(F("SHIFT TO "));
      Serial.print(gearName(requestedGear));
      Serial.print(F(" INHIBITED - VEHICLE MOVING (PRESSURE "));
      Serial.print(inhibitorValue);
      Serial.println(F(")"));
    }

    delay(IDLE_LOOP_MS);
    return;
  }

  // Not blocked: log the next block again.

  lastBlockedGear = NO_GEAR_REQUEST;


  int32_t encoderPosition;


  // Always get the actual position before starting a move.

  if (!readAbsolutePosition(encoderPosition))
  {
    Serial.println(F("POSITION READ ERROR"));

    stopMotion();

    delay(100);

    return;
  }


  Serial.println();

  Serial.print(F("GEAR REQUEST: "));
  Serial.println(gearName(requestedGear));


  // Move toward the requested gear.
  //
  // A different single gear interrupts the movement.
  //
  // No buttons stops the movement.
  //
  // Two or more buttons are ignored and do not cause
  // an accidental gear change.

  bool moveCompleted =
    moveToGear(
      encoderPosition,
      requestedGear,
      requestedGear
    );


  // If the move was interrupted by another valid gear,
  // or by releasing all buttons, the motor is now between
  // gears. Mark it unknown so the next valid selection
  // (even the same gear) reads the position and moves again.

  if (!moveCompleted)
  {
    currentGear = GEAR_UNKNOWN;
    return;
  }


  currentGear = requestedGear;


  delay(IDLE_LOOP_MS);
}
