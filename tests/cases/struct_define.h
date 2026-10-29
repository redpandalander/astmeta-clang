#ifndef STRUCT_DEFINE_H
#define STRUCT_DEFINE_H
#include <inttypes.h>

#ifdef __cplusplus
extern "C" {
#endif	//_cplusplus

#ifdef _MSC_VER
#define ATTRIBUTE_PACKED
#pragma pack(1)
#else
#define ATTRIBUTE_PACKED __attribute__((packed))
#endif
#define STRUCT_MAX_STRING_LENGTH    255
#define CLASS_MAX_STUDENT_COUNT    30

    typedef enum
    {
        PERSON_TYPE_UNKNWON,
        PERSON_TYPE_EMPLOYEE,
        PERSON_TYPE_TEACHER,
        PERSON_TYPE_STUDENT,
    } PERSON_TYPE_E;

    typedef struct ATTRIBUTE_PACKED
    {
        uint16_t person_type;//PERSON_TYPE_E
        uint32_t person_number;//student_number/teacher_number
        char     person_name[STRUCT_MAX_STRING_LENGTH];
        uint8_t sex;
        uint8_t age;
    } person_info_t;

    typedef struct ATTRIBUTE_PACKED
    {
        uint32_t class_number;
        person_info_t class_teacher;
        int8_t student_count;
        person_info_t students[CLASS_MAX_STUDENT_COUNT];
    } class_info_t;


#ifdef _MSC_VER
#pragma pack()
#endif

#ifdef __cplusplus
}	// extern c close
#endif	//_cplusplus

#endif // !STRUCT_DEFINE_H

