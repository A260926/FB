/**
 * @module
 * Body utility.
 */

                                             
import { bufferToFormData } from './buffer.mjs'

const MAX_NESTING_DEPTH = 32
const MAX_NESTED_OBJECTS = 10_000

                                                                         
                            
                                                                      
 
                            
                                                                                      
                                                             
                                                   
                                        
                                                      
                                           
                       
      

                                
          
        
                             
                                        
                                                  
                                             
                 // without options
                                                                                                   
                       
                             
                             
                                        
                                                  
                                                  
                 // without options
                                                                                  
                                  
 

                                
     
                                                                                   
                   
             
                                
                               
                               
                                    
    
                     
                                                              
    
                    
                                                                       
     
              
     
                                                                                        
                   
             
                                
                                      
                                      
    
                     
                                                                           
    
                    
                                                                        
     
              
 

const isRawRequest = (request                       )                     => 'headers' in request // 'headers' method exists only on Request, not on HonoRequest.

/**
 * Parses the body of a request based on the provided options.
 *
 * @template T - The type of the parsed body data.
 * @param {HonoRequest | Request} request - The request object to parse.
 * @param {Partial<ParseBodyOptions>} [options] - Options for parsing the body.
 * @returns {Promise<T>} The parsed body data.
 */
                     
                                                                           
                                   
                     
               
                       
                                   
                                       
               
 
export const parseBody            = async (
  request                       ,
  options = Object.create(null)
) => {
  const { all = false, dot = false } = options

  const headers = isRawRequest(request) ? request.headers : request.raw.headers
  const contentType = headers.get('Content-Type')

  const mediaType = contentType?.split(';')[0].trim().toLowerCase()

  if (mediaType === 'multipart/form-data' || mediaType === 'application/x-www-form-urlencoded') {
    return parseFormData(request, { all, dot })
  }

  return {}
}

/**
 * Parses form data from a request.
 *
 * @template T - The type of the parsed body data.
 * @param {HonoRequest | Request} request - The request object containing form data.
 * @param {ParseBodyOptions} options - Options for parsing the form data.
 * @returns {Promise<T>} The parsed body data.
 */
async function parseFormData                    (
  request                       ,
  options                  
)             {
  if (!isRawRequest(request) && request.bodyCache.formData) {
    return convertFormDataToBodyData   (
      await (request.bodyCache.formData                                ),
      options
    )
  }
  const headers = isRawRequest(request) ? request.headers : request.raw.headers
  const arrayBuffer = await (request           ).arrayBuffer()
  const formDataPromise = bufferToFormData(arrayBuffer, headers.get('Content-Type') || '')
  if (!isRawRequest(request)) {
    // Cache so that a later `c.req.formData()` reuses the already-consumed body
    request.bodyCache.formData = formDataPromise                       
  }
  const formData = await formDataPromise

  if (formData) {
    return convertFormDataToBodyData   (formData, options)
  }

  return {}     
}

/**
 * Converts form data to body data based on the provided options.
 *
 * @template T - The type of the parsed body data.
 * @param {FormData} formData - The form data to convert.
 * @param {ParseBodyOptions} options - Options for parsing the form data.
 * @returns {T} The converted body data.
 */
function convertFormDataToBodyData                               (
  formData          ,
  options                  
)    {
  const form           = Object.create(null)
  const nestingState = { count: 0 }

  formData.forEach((value, key) => {
    const shouldParseAllValues = options.all || key.endsWith('[]')

    if (!shouldParseAllValues) {
      form[key] = value
    } else {
      handleParsingAllValues(form, key, value)
    }
  })

  if (options.dot) {
    Object.entries(form).forEach(([key, value]) => {
      const shouldParseDotValues = key.includes('.')

      if (shouldParseDotValues) {
        handleParsingNestedValues(form, key, value, nestingState)
        delete form[key]
      }
    })
  }

  return form     
}

/**
 * Handles parsing all values for a given key, supporting multiple values as arrays.
 *
 * @param {BodyData} form - The form data object.
 * @param {string} key - The key to parse.
 * @param {FormDataEntryValue} value - The value to assign.
 */
const handleParsingAllValues = (
  form                         ,
  key        ,
  value                    
)       => {
  if (form[key] !== undefined) {
    if (Array.isArray(form[key])) {
      ;(form[key]                     ).push(value)
    } else {
      form[key] = [form[key]                 , value]
    }
  } else {
    if (!key.endsWith('[]')) {
      form[key] = value
    } else {
      form[key] = [value]
    }
  }
}

/**
 * Handles parsing nested values using dot notation keys.
 *
 * @param {BodyData} form - The form data object.
 * @param {string} key - The dot notation key.
 * @param {BodyDataValue} value - The value to assign.
 * @param {{ count: number }} state - The state object tracking nesting depth.
 */
const handleParsingNestedValues = (
  form          ,
  key        ,
  value                                          ,
  state                   
)       => {
  if (/(?:^|\.)(?:__proto__|constructor\.prototype)\./.test(key)) {
    return
  }

  let nestedForm = form
  const keys = key.split('.', MAX_NESTING_DEPTH + 2)
  if (keys.length > MAX_NESTING_DEPTH + 1) {
    throwNestingLimitExceeded()
  }

  keys.forEach((key, index) => {
    if (index === keys.length - 1) {
      nestedForm[key] = value
    } else {
      if (
        !nestedForm[key] ||
        typeof nestedForm[key] !== 'object' ||
        Array.isArray(nestedForm[key]) ||
        nestedForm[key] instanceof File
      ) {
        if (state.count++ >= MAX_NESTED_OBJECTS) {
          throwNestingLimitExceeded()
        }
        nestedForm[key] = Object.create(null)
      }
      nestedForm = nestedForm[key]                       
    }
  })
}

const throwNestingLimitExceeded = ()        => {
  throw new Error('Nesting limit exceeded')
}
