/**
 * @file        sm_data.h
 * @ingroup     components
 * @brief       System state model data.
 * @copyright   Copyright(c) Spashta Dynamics Pvt Ltd. All rights reserved.
 *
 * @{
 */
#ifndef SM_DATA_H
#define SM_DATA_H
#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    //! @brief Initialise state data model
    void sm_dataInit(void);

    //! @brief Commit data from model into NVS
    void sm_dataCommit(void);

#ifdef __cplusplus
}
#endif

#endif /* SM_DATA_H */
